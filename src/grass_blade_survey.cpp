#include "grass_blade_survey.h"

#include "grass_wind.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <set>
#include <unordered_map>
#include <utility>

namespace
{
constexpr size_t kMaxWeighedGrassTextures = 256;
constexpr size_t kGrassLoggedCells = 8;
constexpr size_t kComparedGrassDraws = 6;
constexpr size_t kGrassLoggedTriangles = 12;
constexpr UINT kDeclarationCapacity = MAXD3DDECLLENGTH + 1;
constexpr unsigned kHalfExponentBias = 15;
constexpr unsigned kFloatExponentBias = 127;

struct VertexElement
{
    bool found = false;
    WORD stream = 0;
    WORD offset = 0;
    BYTE type = 0;
    BYTE usageIndex = 0;
};

struct GrassSurveyState
{
    std::unordered_map<const void*, GrassTexcoordWeighting> weighings;
    std::unordered_map<const void*, std::set<std::pair<INT, UINT>>> comparedDraws;
    bool unindexedNoted = false;
};

GrassSurveyState& State()
{
    static GrassSurveyState state;
    return state;
}

template <typename T>
struct Held
{
    T* p = nullptr;
    ~Held()
    {
        if (p)
            p->Release();
    }
};

bool CopyLocked(void* destination, const void* source, size_t bytes)
{
    __try
    {
        std::memcpy(destination, source, bytes);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

VertexElement FindElement(IDirect3DVertexDeclaration9* declaration, BYTE usage);

std::string DeclarationText(IDirect3DVertexDeclaration9* declaration)
{
    D3DVERTEXELEMENT9 elements[kDeclarationCapacity] = {};
    UINT count = kDeclarationCapacity;
    if (!declaration || FAILED(declaration->GetDeclaration(elements, &count)))
        return "unreadable";
    std::string text;
    char element[64];
    for (UINT i = 0; i < count && elements[i].Stream != 0xFF; ++i)
    {
        std::snprintf(element, sizeof(element), "%sstream %u offset %u type %u usage %u index %u", i ? ", " : "",
                      elements[i].Stream, elements[i].Offset, elements[i].Type, elements[i].Usage,
                      elements[i].UsageIndex);
        text += element;
    }
    return text;
}

VertexElement BladeTexcoordElement(IDirect3DVertexDeclaration9* declaration)
{
    const GrassBladeInput input = GrassShaderBladeInput();
    D3DVERTEXELEMENT9 elements[kDeclarationCapacity] = {};
    UINT count = kDeclarationCapacity;
    if (input.found && declaration && SUCCEEDED(declaration->GetDeclaration(elements, &count)))
        for (UINT i = 0; i < count && elements[i].Stream != 0xFF; ++i)
            if (elements[i].Usage == input.usage && elements[i].UsageIndex == input.usageIndex)
                return {true, elements[i].Stream, elements[i].Offset, elements[i].Type, elements[i].UsageIndex};
    return FindElement(declaration, D3DDECLUSAGE_TEXCOORD);
}

VertexElement FindElement(IDirect3DVertexDeclaration9* declaration, BYTE usage)
{
    D3DVERTEXELEMENT9 elements[kDeclarationCapacity] = {};
    UINT count = kDeclarationCapacity;
    VertexElement found;
    if (!declaration || FAILED(declaration->GetDeclaration(elements, &count)))
        return found;
    for (UINT i = 0; i < count && elements[i].Stream != 0xFF; ++i)
        if (elements[i].Usage == usage && (!found.found || elements[i].UsageIndex < found.usageIndex))
            found = {true, elements[i].Stream, elements[i].Offset, elements[i].Type, elements[i].UsageIndex};
    return found;
}

float HalfToFloat(uint16_t half)
{
    const uint32_t sign = (half >> 15) & 1u;
    const uint32_t exponent = (half >> 10) & 0x1Fu;
    const uint32_t mantissa = half & 0x3FFu;
    if (exponent == 0)
        return (sign ? -1.0f : 1.0f) * std::ldexp(static_cast<float>(mantissa), -24);
    const uint32_t bits = (sign << 31) | ((exponent - kHalfExponentBias + kFloatExponentBias) << 23) | (mantissa << 13);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool ReadComponent(const unsigned char* vertex, BYTE type, int component, float& value)
{
    switch (type)
    {
    case D3DDECLTYPE_FLOAT2:
    case D3DDECLTYPE_FLOAT3:
    case D3DDECLTYPE_FLOAT4:
        std::memcpy(&value, vertex + component * sizeof(float), sizeof(float));
        return true;
    case D3DDECLTYPE_FLOAT16_2:
    case D3DDECLTYPE_FLOAT16_4:
    {
        uint16_t half = 0;
        std::memcpy(&half, vertex + component * sizeof(uint16_t), sizeof(half));
        value = HalfToFloat(half);
        return true;
    }
    default:
        return false;
    }
}

bool ReadIndices(IDirect3DDevice9* dev, INT baseVertex, UINT startIndex, UINT count, std::vector<uint32_t>& indices)
{
    Held<IDirect3DIndexBuffer9> buffer;
    D3DINDEXBUFFER_DESC desc = {};
    if (FAILED(dev->GetIndices(&buffer.p)) || !buffer.p || FAILED(buffer.p->GetDesc(&desc)))
        return false;
    const UINT size = desc.Format == D3DFMT_INDEX32 ? 4 : 2;
    void* locked = nullptr;
    if (FAILED(buffer.p->Lock(startIndex * size, count * size, &locked, D3DLOCK_READONLY)) || !locked)
        return false;
    std::vector<unsigned char> raw(static_cast<size_t>(count) * size);
    const bool copied = CopyLocked(raw.data(), locked, raw.size());
    buffer.p->Unlock();
    if (!copied)
        return false;
    indices.resize(count);
    for (UINT i = 0; i < count; ++i)
    {
        uint32_t index = 0;
        std::memcpy(&index, raw.data() + static_cast<size_t>(i) * size, size);
        indices[i] = static_cast<uint32_t>(static_cast<INT>(index) + baseVertex);
    }
    return true;
}

bool ReadBlades(IDirect3DVertexBuffer9* buffer, UINT streamOffset, UINT stride, const VertexElement& position,
                const VertexElement& texcoord, uint32_t vertexCount, std::vector<GrassBladeVertex>& vertices)
{
    D3DVERTEXBUFFER_DESC desc = {};
    if (FAILED(buffer->GetDesc(&desc)) || streamOffset >= desc.Size ||
        vertexCount > (desc.Size - streamOffset) / stride)
        return false;
    void* locked = nullptr;
    const UINT bytes = vertexCount * stride;
    if (FAILED(buffer->Lock(streamOffset, bytes, &locked, D3DLOCK_READONLY)) || !locked)
        return false;
    std::vector<unsigned char> raw(bytes);
    const bool copied = CopyLocked(raw.data(), locked, raw.size());
    buffer->Unlock();
    if (!copied)
        return false;
    vertices.resize(vertexCount);
    for (uint32_t i = 0; i < vertexCount; ++i)
    {
        const unsigned char* vertex = raw.data() + static_cast<size_t>(i) * stride;
        if (!ReadComponent(vertex + position.offset, position.type, 2, vertices[i].z) ||
            !ReadComponent(vertex + texcoord.offset, texcoord.type, 1, vertices[i].v) ||
            !ReadComponent(vertex + texcoord.offset, texcoord.type, 0, vertices[i].u))
            return false;
    }
    return true;
}

void TextureSize(IDirect3DBaseTexture9* texture, UINT& width, UINT& height)
{
    D3DSURFACE_DESC desc = {};
    width = height = 0;
    if (texture && texture->GetType() == D3DRTYPE_TEXTURE &&
        SUCCEEDED(static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0, &desc)))
    {
        width = desc.Width;
        height = desc.Height;
    }
}

std::vector<GrassBladeSpan> MergedSpans(std::vector<GrassBladeSpan> spans)
{
    std::sort(spans.begin(), spans.end(),
              [](const GrassBladeSpan& a, const GrassBladeSpan& b) { return a.tipV < b.tipV; });
    std::vector<GrassBladeSpan> cells;
    for (const GrassBladeSpan& span : spans)
    {
        if (!cells.empty() && span.tipV < cells.back().baseV - kGrassTexcoordTie)
            cells.back().baseV = std::max(cells.back().baseV, span.baseV);
        else
            cells.push_back(span);
    }
    return cells;
}

std::string CellsText(const std::vector<GrassBladeSpan>& cells)
{
    std::string text;
    char cell[32];
    for (size_t i = 0; i < cells.size() && i < kGrassLoggedCells; ++i)
    {
        std::snprintf(cell, sizeof(cell), "%s%.2f-%.2f", i ? ", " : "", cells[i].tipV, cells[i].baseV);
        text += cell;
    }
    if (cells.size() > kGrassLoggedCells)
        text += ", ...";
    return text.empty() ? "none" : text;
}

void LogLayout(const void* texture, UINT width, UINT height, const D3DVERTEXBUFFER_DESC& desc, BYTE usageIndex,
               const GrassBladeLayout& layout, const GrassTexcoordWeighting& weighting)
{
    char weighed[160] = "wind left on the stock v weighting";
    if (weighting.remapped && weighting.split < kGrassNoSecondCell)
        std::snprintf(weighed, sizeof(weighed),
                      "wind weighted per blade row, v %.2f to %.2f and v %.2f to %.2f (tips to bases), split at %.2f",
                      weighting.first.tipV, weighting.first.baseV, weighting.second.tipV, weighting.second.baseV,
                      weighting.split);
    else if (weighting.remapped)
        std::snprintf(weighed, sizeof(weighed), "wind weighted from v %.2f at the tips to %.2f at the bases",
                      weighting.first.tipV, weighting.first.baseV);
    VF_LOG_INFO("grass blades: texture %p %ux%u, vertex buffer pool %u usage 0x%X, texcoord%u; %u triangles, %u "
                "upright, tips lower in v %u, higher %u; tip v %.2f..%.2f, base v %.2f..%.2f, tallest %.2f yd, sway "
                "at the tips %.2f, blade cells in v %s; %s",
                texture, width, height, static_cast<unsigned>(desc.Pool), static_cast<unsigned>(desc.Usage),
                static_cast<unsigned>(usageIndex), layout.triangles, layout.upright, layout.tipsLowerInV,
                layout.tipsHigherInV, layout.tipVMin, layout.tipVMax, layout.baseVMin, layout.baseVMax,
                layout.tallest, layout.meanTipSway, CellsText(layout.cells).c_str(), weighed);
}

void LogFirstTriangles(const void* texture, const std::vector<GrassBladeVertex>& vertices,
                       const std::vector<uint32_t>& indices)
{
    static std::set<const void*> logged;
    if (!logged.insert(texture).second)
        return;
    for (size_t t = 0; t + 2 < indices.size() && t < kGrassLoggedTriangles * 3; t += 3)
    {
        std::string line;
        char corner[64];
        for (size_t c = 0; c < 3; ++c)
        {
            const uint32_t i = indices[t + c];
            if (i >= vertices.size())
                continue;
            std::snprintf(corner, sizeof(corner), " (z %.3f u %.3f v %.3f)", vertices[i].z, vertices[i].u,
                          vertices[i].v);
            line += corner;
        }
        VF_LOG_INFO("grass blades: texture %p triangle %zu:%s", texture, t / 3, line.c_str());
    }
}

GrassCellWeighting CellWeighting(float tipV, float baseV)
{
    const float still = GrassStillBase();
    const float span = baseV - tipV;
    GrassCellWeighting cell;
    cell.tipV = tipV;
    cell.baseV = baseV;
    cell.offset = baseV - 1.0f - still * span;
    cell.scale = 1.0f / (span * (1.0f - still));
    return cell;
}

GrassTexcoordWeighting WeightingFrom(float tipV, float baseV)
{
    GrassTexcoordWeighting weighting;
    weighting.remapped = true;
    weighting.first = CellWeighting(tipV, baseV);
    weighting.second = weighting.first;
    return weighting;
}

GrassTexcoordWeighting TwoCellWeighting(const GrassBladeSpan& upper, const GrassBladeSpan& lower)
{
    GrassTexcoordWeighting weighting;
    weighting.remapped = true;
    weighting.first = CellWeighting(upper.tipV, upper.baseV);
    weighting.second = CellWeighting(lower.tipV, lower.baseV);
    weighting.split = 0.5f * (upper.baseV + lower.tipV);
    return weighting;
}

GrassTexcoordWeighting WeighedTexture(IDirect3DDevice9* dev, IDirect3DBaseTexture9* texture, D3DPRIMITIVETYPE type,
                                      INT baseVertex, UINT startIndex, UINT primitives)
{
    Held<IDirect3DVertexDeclaration9> declaration;
    dev->GetVertexDeclaration(&declaration.p);
    const VertexElement position = FindElement(declaration.p, D3DDECLUSAGE_POSITION);
    const VertexElement texcoord = BladeTexcoordElement(declaration.p);
    static bool declarationLogged = false;
    if (!declarationLogged)
    {
        declarationLogged = true;
        VF_LOG_INFO("grass blades: vertex declaration %s", DeclarationText(declaration.p).c_str());
    }
    Held<IDirect3DVertexBuffer9> buffer;
    UINT streamOffset = 0;
    UINT stride = 0;
    D3DVERTEXBUFFER_DESC desc = {};
    const bool bound = position.found && texcoord.found && position.stream == texcoord.stream &&
                       SUCCEEDED(dev->GetStreamSource(position.stream, &buffer.p, &streamOffset, &stride)) &&
                       buffer.p && SUCCEEDED(buffer.p->GetDesc(&desc));
    UINT width = 0;
    UINT height = 0;
    TextureSize(texture, width, height);
    std::vector<uint32_t> indices;
    std::vector<GrassBladeVertex> vertices;
    const bool read = bound && type == D3DPT_TRIANGLELIST && stride > 0 &&
                      ReadIndices(dev, baseVertex, startIndex, primitives * 3, indices) && !indices.empty() &&
                      ReadBlades(buffer.p, streamOffset, stride, position, texcoord,
                                 *std::max_element(indices.begin(), indices.end()) + 1, vertices);
    if (!read)
    {
        VF_LOG_INFO("grass blades: texture %p %ux%u, vertex buffer pool %u usage 0x%X, primitive type %u, position "
                    "type %u, texcoord%u type %u: not readable; wind left on the stock v weighting",
                    static_cast<void*>(texture), width, height, static_cast<unsigned>(desc.Pool),
                    static_cast<unsigned>(desc.Usage), static_cast<unsigned>(type),
                    static_cast<unsigned>(position.type), static_cast<unsigned>(texcoord.usageIndex),
                    static_cast<unsigned>(texcoord.type));
        return StockGrassWeighting();
    }
    const GrassBladeLayout layout = SurveyGrassBlades(vertices, indices);
    const GrassTexcoordWeighting weighting = GrassWeightingForBlades(layout);
    LogLayout(texture, width, height, desc, texcoord.usageIndex, layout, weighting);
    LogFirstTriangles(texture, vertices, indices);
    return weighting;
}
}

GrassBladeLayout SurveyGrassBlades(const std::vector<GrassBladeVertex>& vertices,
                                   const std::vector<uint32_t>& triangleIndices)
{
    GrassBladeLayout layout;
    std::vector<GrassBladeSpan> spans;
    double swaySum = 0.0;
    bool first = true;
    for (size_t t = 0; t + 2 < triangleIndices.size(); t += 3)
    {
        ++layout.triangles;
        const uint32_t corners[3] = {triangleIndices[t], triangleIndices[t + 1], triangleIndices[t + 2]};
        if (std::any_of(corners, corners + 3, [&](uint32_t i) { return i >= vertices.size(); }))
            continue;
        const auto byHeight = [&](uint32_t a, uint32_t b) { return vertices[a].z < vertices[b].z; };
        const GrassBladeVertex& base = vertices[*std::min_element(corners, corners + 3, byHeight)];
        const GrassBladeVertex& tip = vertices[*std::max_element(corners, corners + 3, byHeight)];
        const float height = tip.z - base.z;
        if (height < kGrassBladeMinHeight)
            continue;
        ++layout.upright;
        layout.tipsLowerInV += tip.v < base.v - kGrassTexcoordTie ? 1 : 0;
        if (tip.v < base.v - kGrassTexcoordTie)
            spans.push_back({tip.v, base.v});
        layout.tipsHigherInV += tip.v > base.v + kGrassTexcoordTie ? 1 : 0;
        layout.tipVMin = first ? tip.v : std::min(layout.tipVMin, tip.v);
        layout.tipVMax = first ? tip.v : std::max(layout.tipVMax, tip.v);
        layout.baseVMin = first ? base.v : std::min(layout.baseVMin, base.v);
        layout.baseVMax = first ? base.v : std::max(layout.baseVMax, base.v);
        layout.tallest = std::max(layout.tallest, height);
        swaySum += GrassSwayWeightAt(tip.v);
        first = false;
    }
    layout.meanTipSway = layout.upright ? static_cast<float>(swaySum / layout.upright) : 0.0f;
    layout.cells = MergedSpans(spans);
    return layout;
}

GrassTexcoordWeighting StockGrassWeighting()
{
    GrassTexcoordWeighting stock = WeightingFrom(0.0f, 1.0f);
    stock.remapped = false;
    return stock;
}

bool SameGrassWeighting(const GrassTexcoordWeighting& a, const GrassTexcoordWeighting& b)
{
    return a.remapped == b.remapped && a.first.offset == b.first.offset && a.first.scale == b.first.scale &&
           a.second.offset == b.second.offset && a.second.scale == b.second.scale && a.split == b.split;
}

GrassTexcoordWeighting GrassWeightingForBlades(const GrassBladeLayout& layout)
{
    const float agreeing = kGrassLayoutAgreement * static_cast<float>(layout.upright);
    if (layout.upright < kGrassLayoutMinUpright)
        return StockGrassWeighting();
    if (layout.cells.size() == 2 &&
        static_cast<float>(layout.tipsLowerInV) >= kGrassCellAgreement * static_cast<float>(layout.upright) &&
        layout.cells[1].tipV - layout.cells[0].baseV >= kGrassCellMinGap &&
        layout.cells[0].baseV - layout.cells[0].tipV >= kGrassLayoutMinSpan &&
        layout.cells[1].baseV - layout.cells[1].tipV >= kGrassLayoutMinSpan)
        return TwoCellWeighting(layout.cells[0], layout.cells[1]);
    if (static_cast<float>(layout.tipsLowerInV) >= agreeing)
    {
        if (layout.baseVMax - layout.tipVMin < kGrassLayoutMinSpan ||
            (layout.tipVMin <= kGrassStockTipV && layout.baseVMax >= kGrassStockBaseV))
            return StockGrassWeighting();
        return WeightingFrom(layout.tipVMin, layout.baseVMax);
    }
    if (static_cast<float>(layout.tipsHigherInV) >= agreeing && layout.tipVMax - layout.baseVMin >= kGrassLayoutMinSpan)
        return WeightingFrom(layout.tipVMax, layout.baseVMin);
    return StockGrassWeighting();
}

void NoteGrassDrawnWithoutIndices(const char* call)
{
    GrassSurveyState& state = State();
    if (state.unindexedNoted)
        return;
    state.unindexedNoted = true;
    VF_LOG_INFO("grass blades: grass drawn with %s, which the blade survey does not read", call);
}

GrassTexcoordWeighting GrassWeightingForDraw(IDirect3DDevice9* dev, D3DPRIMITIVETYPE type, INT baseVertex,
                                             UINT startIndex, UINT primitives)
{
    GrassSurveyState& state = State();
    Held<IDirect3DBaseTexture9> texture;
    if (!dev || FAILED(dev->GetTexture(0, &texture.p)) || !texture.p)
        return StockGrassWeighting();
    const auto found = state.weighings.find(texture.p);
    if (found != state.weighings.end())
    {
        std::set<std::pair<INT, UINT>>& compared = state.comparedDraws[texture.p];
        if (compared.size() < kComparedGrassDraws && compared.insert({baseVertex, startIndex}).second)
            WeighedTexture(dev, texture.p, type, baseVertex, startIndex, primitives);
        return found->second;
    }
    if (state.weighings.size() >= kMaxWeighedGrassTextures)
        return StockGrassWeighting();
    const GrassTexcoordWeighting weighting = WeighedTexture(dev, texture.p, type, baseVertex, startIndex, primitives);
    state.weighings.emplace(texture.p, weighting);
    state.comparedDraws[texture.p].insert({baseVertex, startIndex});
    return weighting;
}
