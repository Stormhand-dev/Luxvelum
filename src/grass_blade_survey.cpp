#include "grass_blade_survey.h"

#include "grass_wind.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <utility>

namespace
{
constexpr unsigned kMaxSurveyedGrassDraws = 24;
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
    std::set<std::pair<const void*, const void*>> seen;
    unsigned logged = 0;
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
            !ReadComponent(vertex + texcoord.offset, texcoord.type, 1, vertices[i].v))
            return false;
    }
    return true;
}

void TextureSize(IDirect3DBaseTexture9* texture, UINT& width, UINT& height)
{
    Held<IDirect3DTexture9> flat;
    D3DSURFACE_DESC desc = {};
    width = height = 0;
    if (texture && SUCCEEDED(texture->QueryInterface(IID_IDirect3DTexture9, reinterpret_cast<void**>(&flat.p))) &&
        flat.p && SUCCEEDED(flat.p->GetLevelDesc(0, &desc)))
    {
        width = desc.Width;
        height = desc.Height;
    }
}

void LogLayout(const void* texture, UINT width, UINT height, const D3DVERTEXBUFFER_DESC& desc, BYTE usageIndex,
               const GrassBladeLayout& layout)
{
    VF_LOG_INFO("grass blades: texture %p %ux%u, vertex buffer pool %u usage 0x%X, texcoord%u; %u triangles, %u "
                "upright, tips lower in v %u, higher %u; tip v %.2f..%.2f, base v %.2f..%.2f, tallest %.2f yd, sway "
                "at the tips %.2f",
                texture, width, height, static_cast<unsigned>(desc.Pool), static_cast<unsigned>(desc.Usage),
                static_cast<unsigned>(usageIndex), layout.triangles, layout.upright, layout.tipsLowerInV,
                layout.tipsHigherInV, layout.tipVMin, layout.tipVMax, layout.baseVMin, layout.baseVMax,
                layout.tallest, layout.meanTipSway);
}
}

GrassBladeLayout SurveyGrassBlades(const std::vector<GrassBladeVertex>& vertices,
                                   const std::vector<uint32_t>& triangleIndices)
{
    GrassBladeLayout layout;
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
    return layout;
}

bool GrassBladeSurveyOpen()
{
    return State().logged < kMaxSurveyedGrassDraws;
}

void NoteGrassDrawnWithoutIndices(const char* call)
{
    GrassSurveyState& state = State();
    if (state.unindexedNoted)
        return;
    state.unindexedNoted = true;
    VF_LOG_INFO("grass blades: grass drawn with %s, which the blade survey does not read", call);
}

void SurveyGrassDraw(IDirect3DDevice9* dev, D3DPRIMITIVETYPE type, INT baseVertex, UINT startIndex, UINT primitives)
{
    GrassSurveyState& state = State();
    if (!dev || state.logged >= kMaxSurveyedGrassDraws)
        return;
    Held<IDirect3DBaseTexture9> texture;
    Held<IDirect3DVertexDeclaration9> declaration;
    dev->GetTexture(0, &texture.p);
    dev->GetVertexDeclaration(&declaration.p);
    const VertexElement position = FindElement(declaration.p, D3DDECLUSAGE_POSITION);
    const VertexElement texcoord = FindElement(declaration.p, D3DDECLUSAGE_TEXCOORD);
    Held<IDirect3DVertexBuffer9> buffer;
    UINT streamOffset = 0;
    UINT stride = 0;
    if (!position.found || !texcoord.found || position.stream != texcoord.stream ||
        FAILED(dev->GetStreamSource(position.stream, &buffer.p, &streamOffset, &stride)) || !buffer.p)
        return;
    if (!state.seen.insert({texture.p, buffer.p}).second)
        return;
    ++state.logged;
    D3DVERTEXBUFFER_DESC desc = {};
    buffer.p->GetDesc(&desc);
    UINT width = 0;
    UINT height = 0;
    TextureSize(texture.p, width, height);
    std::vector<uint32_t> indices;
    std::vector<GrassBladeVertex> vertices;
    const bool read = type == D3DPT_TRIANGLELIST && stride > 0 &&
                      ReadIndices(dev, baseVertex, startIndex, primitives * 3, indices) && !indices.empty() &&
                      ReadBlades(buffer.p, streamOffset, stride, position, texcoord,
                                 *std::max_element(indices.begin(), indices.end()) + 1, vertices);
    if (!read)
    {
        VF_LOG_INFO("grass blades: texture %p %ux%u, vertex buffer pool %u usage 0x%X, primitive type %u, position "
                    "type %u, texcoord%u type %u: not readable",
                    static_cast<void*>(texture.p), width, height, static_cast<unsigned>(desc.Pool),
                    static_cast<unsigned>(desc.Usage), static_cast<unsigned>(type),
                    static_cast<unsigned>(position.type), static_cast<unsigned>(texcoord.usageIndex),
                    static_cast<unsigned>(texcoord.type));
        return;
    }
    LogLayout(texture.p, width, height, desc, texcoord.usageIndex, SurveyGrassBlades(vertices, indices));
}
