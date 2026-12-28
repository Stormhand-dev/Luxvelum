#include "still_clutter.h"

#include "engine.h"
#include "log.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <iterator>

#include <windows.h>

namespace
{
constexpr const char* kStillNames[] = {"bon",  "bone", "bones", "skull", "skullrock", "roc", "rock", "rocks", "stn",
                                       "stone", "she", "shel",  "shell", "shl",       "cry", "mus",  "mush",  "fun"};
constexpr float kSameLengthShare = 0.1f;
constexpr float kMinSpan = 1.0e-3f;
constexpr size_t kLongestName = 64;
constexpr uint32_t kMostClutterIds = 65536;
constexpr uint32_t kMostModelVertices = 4096;
constexpr uint32_t kModelMagic = 0x3032444Du;

struct NativeClutter
{
    uintptr_t record;
    uintptr_t model;
    uintptr_t texture;
};

struct NativeModelVertex
{
    float position[3];
    uint8_t boneWeights[4];
    uint8_t boneIndices[4];
    float normal[3];
    float texcoord[2];
    float secondTexcoord[2];
};

uint64_t TexcoordKey(const float* texcoord)
{
    uint32_t bits[2];
    std::memcpy(bits, texcoord, sizeof(bits));
    return (static_cast<uint64_t>(bits[0]) << 32) | bits[1];
}

float Distance(const ClutterVertex& a, const ClutterVertex& b)
{
    return std::hypot(a.position[0] - b.position[0], a.position[1] - b.position[1], a.position[2] - b.position[2]);
}

bool SameTexcoord(const ClutterVertex& a, const ClutterVertex& b)
{
    return TexcoordKey(a.texcoord) == TexcoordKey(b.texcoord);
}

bool FitsAtScale(const std::vector<ClutterVertex>& model, uint32_t anchor, const std::vector<ClutterVertex>& part,
                 float scale)
{
    return std::all_of(part.begin(), part.end(), [&](const ClutterVertex& drawn) {
        const float distance = Distance(drawn, part[0]);
        return std::any_of(model.begin(), model.end(), [&](const ClutterVertex& vertex) {
            const float expected = scale * Distance(vertex, model[anchor]);
            return SameTexcoord(vertex, drawn) &&
                   std::fabs(distance - expected) <= kSameLengthShare * expected + kMinSpan;
        });
    });
}

template <typename Value>
Value ClientValue(uintptr_t address)
{
    Value value;
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
    return value;
}

bool CopyModelName(uintptr_t record, char (&name)[kLongestName])
{
    const char* text = reinterpret_cast<const char*>(ClientValue<uintptr_t>(record + engine::kClutterRecordName));
    size_t length = 0;
    while (length + 1 < kLongestName && text[length])
    {
        name[length] = text[length];
        ++length;
    }
    name[length] = 0;
    return length > 0;
}

uint32_t ReadModelVerticesUnsafe(uintptr_t model, NativeModelVertex* out)
{
    if (!(ClientValue<uint8_t>(model + engine::kModelLoadedFlag) & 1u))
        return 0;
    const uintptr_t shared = ClientValue<uintptr_t>(model + engine::kModelShared);
    const uintptr_t data = shared ? ClientValue<uintptr_t>(shared + engine::kSharedModelData) : 0;
    if (!data || ClientValue<uint32_t>(data) != kModelMagic)
        return 0;
    const uint32_t count = ClientValue<uint32_t>(data + engine::kModelVertexCount);
    const uintptr_t vertices = ClientValue<uintptr_t>(data + engine::kModelVertices);
    if (!vertices || count == 0 || count > kMostModelVertices)
        return 0;
    std::memcpy(out, reinterpret_cast<const void*>(vertices), count * sizeof(NativeModelVertex));
    return count;
}

enum class ClutterRead
{
    Unloaded,
    Sways,
    Still,
};

ClutterRead ReadClutterUnsafe(uint32_t id, char (&name)[kLongestName], NativeModelVertex* vertices, uint32_t& count)
{
    const uintptr_t table = ClientValue<uintptr_t>(engine::kClutterTable);
    const uintptr_t entry = table ? ClientValue<uintptr_t>(table + id * sizeof(uint32_t)) : 0;
    if (!entry)
        return ClutterRead::Unloaded;
    const NativeClutter clutter = ClientValue<NativeClutter>(entry);
    if (!clutter.record || !clutter.model)
        return ClutterRead::Unloaded;
    if (!CopyModelName(clutter.record, name) || !NamesStillClutter(name))
        return ClutterRead::Sways;
    count = ReadModelVerticesUnsafe(clutter.model, vertices);
    return count > 0 ? ClutterRead::Still : ClutterRead::Unloaded;
}

bool ReadClutter(uint32_t id, char (&name)[kLongestName], NativeModelVertex* vertices, uint32_t& count,
                 ClutterRead& result)
{
    __try
    {
        result = ReadClutterUnsafe(id, name, vertices, count);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

bool ReadClutterCount(uint32_t& count)
{
    __try
    {
        count = ClientValue<uint32_t>(engine::kClutterCount);
        return count > 0 && count <= kMostClutterIds;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

struct ClientClutter
{
    StillClutterCatalog catalog;
    std::vector<bool> known;
    std::vector<NativeModelVertex> scratch;
    bool failed = false;
};

void ReadNewClutter(ClientClutter& clutter)
{
    uint32_t ids = 0;
    if (clutter.failed || !ReadClutterCount(ids))
        return;
    clutter.known.resize(ids, false);
    clutter.scratch.resize(kMostModelVertices);
    for (uint32_t id = 0; id < ids; ++id)
    {
        if (clutter.known[id])
            continue;
        char name[kLongestName] = {};
        uint32_t count = 0;
        ClutterRead read = ClutterRead::Unloaded;
        if (!ReadClutter(id, name, clutter.scratch.data(), count, read))
        {
            clutter.failed = true;
            VF_LOG_ERROR("grass blades: the client's table of ground clutter could not be read at id %u; textures that "
                         "hold solids stay still as a whole", id);
            return;
        }
        if (read == ClutterRead::Unloaded)
            continue;
        clutter.known[id] = true;
        clutter.catalog.NoteReadable();
        if (read != ClutterRead::Still)
            continue;
        std::vector<ClutterVertex> model(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            std::memcpy(model[i].position, clutter.scratch[i].position, sizeof(model[i].position));
            std::memcpy(model[i].texcoord, clutter.scratch[i].texcoord, sizeof(model[i].texcoord));
        }
        clutter.catalog.Add(model);
        VF_LOG_INFO("grass blades: %s is no plant and stays still (%u vertices)", name, count);
    }
}
}

bool NamesStillClutter(const char* modelName)
{
    std::string name = modelName ? modelName : "";
    const size_t folder = name.find_last_of("\\/");
    if (folder != std::string::npos)
        name.erase(0, folder + 1);
    name = name.substr(0, name.find('.'));
    while (!name.empty() && (std::isdigit(static_cast<unsigned char>(name.back())) || name.back() == '_'))
        name.pop_back();
    for (char& letter : name)
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    return std::any_of(std::begin(kStillNames), std::end(kStillNames), [&name](const char* still) {
        const size_t length = std::strlen(still);
        return name.size() >= length && name.compare(name.size() - length, length, still) == 0;
    });
}

void StillClutterCatalog::Add(const std::vector<ClutterVertex>& model)
{
    m_readable = true;
    const uint32_t index = static_cast<uint32_t>(m_models.size());
    m_models.push_back(model);
    for (uint32_t i = 0; i < model.size(); ++i)
        m_places[TexcoordKey(model[i].texcoord)].push_back({index, i});
}

bool StillClutterCatalog::PartOf(const std::vector<ClutterVertex>& model, uint32_t anchor,
                                 const std::vector<ClutterVertex>& part) const
{
    size_t farthest = 0;
    for (size_t i = 1; i < part.size(); ++i)
        if (Distance(part[i], part[0]) > Distance(part[farthest], part[0]))
            farthest = i;
    const float span = Distance(part[farthest], part[0]);
    if (span < kMinSpan)
        return true;
    return std::any_of(model.begin(), model.end(), [&](const ClutterVertex& vertex) {
        const float modelled = Distance(vertex, model[anchor]);
        return SameTexcoord(vertex, part[farthest]) && modelled >= kMinSpan &&
               FitsAtScale(model, anchor, part, span / modelled);
    });
}

bool StillClutterCatalog::Holds(const std::vector<ClutterVertex>& part) const
{
    if (part.empty())
        return false;
    const auto places = m_places.find(TexcoordKey(part[0].texcoord));
    return places != m_places.end() &&
           std::any_of(places->second.begin(), places->second.end(), [&](const Place& place) {
               return PartOf(m_models[place.model], place.vertex, part);
           });
}

const StillClutterCatalog& ClientStillClutter()
{
    static ClientClutter clutter;
    ReadNewClutter(clutter);
    return clutter.catalog;
}
