#include "engine_ships.h"

#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace
{
constexpr uintptr_t kTransportLinkOffset = 0x00ADB74C;
constexpr uintptr_t kFirstTransport = 0x00ADB754;
constexpr uint32_t kTransportLink = 0x198;
constexpr uintptr_t kListEndMarker = 1;
constexpr uintptr_t kObjectGuid = 0x30;
constexpr uintptr_t kGameObjectBehaviour = 0x1A0;
constexpr uintptr_t kShipBehaviourTable = 0x00A348C0;
constexpr uintptr_t kBehaviourWorldObject = 0x10;
constexpr uintptr_t kBehaviourSpeed = 0x2C;
constexpr uintptr_t kPlacementMatrix = 0x70;
constexpr uintptr_t kPlacementMapObject = 0xF4;
constexpr uintptr_t kMapObjectGroupCount = 0x16C;
constexpr uintptr_t kMapObjectBounds = 0x1A8;
constexpr uintptr_t kMapObjectLoaded = 0x1E0;
constexpr uintptr_t kMapObjectGroups = 0x1F8;
constexpr uintptr_t kGroupBounds = 0x34;
constexpr uintptr_t kGroupIndices = 0xE0;
constexpr uintptr_t kGroupVertices = 0xE8;
constexpr uintptr_t kGroupTriangleCount = 0x150;
constexpr uintptr_t kGroupVertexCount = 0x15C;
constexpr uintptr_t kGroupRuntimeFlags = 0x198;
constexpr uint32_t kGroupLoaded = 1;
constexpr uint32_t kMostTransports = 256;
constexpr uint32_t kMostNativeShips = 32;
constexpr uint32_t kMostGroups = 512;
constexpr size_t kMostSeenHulls = 32;
constexpr float kSameWaterline = 1.0f;
constexpr float kUprightRise = 0.5f;
constexpr uint32_t kMostTriangles = 65536;
constexpr float kLongestShip = 400.0f;
constexpr float kFastestShip = 200.0f;
constexpr float kNarrowestHull = 0.5f;
constexpr int kEdgeSamples = 6;
constexpr float kNothingYet = 1.0e9f;

const ClientCodeGuard kShipLayout[] = {
    {"first transport", 0x0074B6E4, 6, {0x8B, 0x1D, 0x54, 0xB7, 0xAD, 0x00}},
    {"transport's behaviour", 0x0074B709, 6, {0x8B, 0x8B, 0xA0, 0x01, 0x00, 0x00}},
    {"next transport", 0x0074B71B, 9, {0xA1, 0x4C, 0xB7, 0xAD, 0x00, 0x8B, 0x5C, 0x18, 0x04}},
    {"ship behaviour", 0x007141E1, 6, {0xC7, 0x06, 0xC0, 0x48, 0xA3, 0x00}},
    {"transport's speed", 0x0070C5EA, 3, {0xD9, 0x5E, 0x2C}},
    {"map object's matrix", 0x007B67CE, 3, {0x8D, 0x4E, 0x70}},
    {"map object's groups", 0x007AF74D, 6, {0x8B, 0xB1, 0x6C, 0x01, 0x00, 0x00}},
    {"map object's loaded groups", 0x007AF75D, 14,
     {0x81, 0xC1, 0xF8, 0x01, 0x00, 0x00, 0x8B, 0x39, 0x84, 0x87, 0x98, 0x01, 0x00, 0x00}},
    {"map object's bounds", 0x007AE62F, 6, {0x8B, 0x91, 0xA8, 0x01, 0x00, 0x00}},
    {"group's indices", 0x007D7F76, 6, {0x89, 0xB1, 0xE0, 0x00, 0x00, 0x00}},
    {"group's vertices", 0x007D7F94, 6, {0x89, 0xB1, 0xE8, 0x00, 0x00, 0x00}},
    {"group's vertex count", 0x007D7FA0, 6, {0x89, 0x91, 0x5C, 0x01, 0x00, 0x00}},
};

struct SeenHull
{
    uintptr_t mapObject = 0;
    float waterline = 0.0f;
    HullOutline outline;
};

struct NativeShip
{
    uint64_t guid = 0;
    uintptr_t mapObject = 0;
    float speed = 0.0f;
    float localToWorld[16] = {};
    float bounds[6] = {};
};

template <typename T>
T Read(uintptr_t address)
{
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
    return value;
}

bool PlausibleShip(const NativeShip& ship)
{
    for (float value : ship.localToWorld)
        if (!std::isfinite(value))
            return false;
    for (int axis = 0; axis < 3; ++axis)
        if (!(ship.bounds[axis + 3] > ship.bounds[axis]) || ship.bounds[axis + 3] - ship.bounds[axis] > kLongestShip)
            return false;
    return ship.speed >= 0.0f && ship.speed <= kFastestShip;
}

bool ReadShipUnsafe(uintptr_t transport, NativeShip& ship)
{
    const uintptr_t behaviour = Read<uintptr_t>(transport + kGameObjectBehaviour);
    if (!behaviour || Read<uint32_t>(behaviour) != kShipBehaviourTable)
        return false;
    const uintptr_t placement = Read<uintptr_t>(behaviour + kBehaviourWorldObject);
    ship.mapObject = placement ? Read<uintptr_t>(placement + kPlacementMapObject) : 0;
    if (!ship.mapObject || !Read<uint32_t>(ship.mapObject + kMapObjectLoaded))
        return false;
    ship.guid = Read<uint64_t>(transport + kObjectGuid);
    ship.speed = Read<float>(behaviour + kBehaviourSpeed);
    std::memcpy(ship.localToWorld, reinterpret_cast<const void*>(placement + kPlacementMatrix),
                sizeof(ship.localToWorld));
    std::memcpy(ship.bounds, reinterpret_cast<const void*>(ship.mapObject + kMapObjectBounds), sizeof(ship.bounds));
    return PlausibleShip(ship);
}

uint32_t ReadShipsUnsafe(NativeShip* out, uint32_t capacity)
{
    uint32_t count = 0;
    if (Read<uint32_t>(kTransportLinkOffset) != kTransportLink)
        return 0;
    uintptr_t transport = Read<uintptr_t>(kFirstTransport);
    for (uint32_t visited = 0; transport && !(transport & kListEndMarker) && visited < kMostTransports; ++visited)
    {
        if (count < capacity && ReadShipUnsafe(transport, out[count]))
            ++count;
        transport = Read<uintptr_t>(transport + kTransportLink + sizeof(uint32_t));
    }
    return count;
}

uint32_t ReadShips(NativeShip* out, uint32_t capacity)
{
    __try
    {
        return ReadShipsUnsafe(out, capacity);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return 0;
    }
}

bool AddGroupUnsafe(uintptr_t group, float waterline, HullOutlineBuilder& builder)
{
    if (!group || !(Read<uint32_t>(group + kGroupRuntimeFlags) & kGroupLoaded))
        return false;
    if (Read<float>(group + kGroupBounds + 2 * sizeof(float)) > waterline ||
        Read<float>(group + kGroupBounds + 5 * sizeof(float)) < waterline)
        return true;
    const uint32_t triangles = Read<uint32_t>(group + kGroupTriangleCount);
    const uint32_t vertexCount = Read<uint32_t>(group + kGroupVertexCount);
    const auto* indices = reinterpret_cast<const uint16_t*>(Read<uintptr_t>(group + kGroupIndices));
    const auto* vertices = reinterpret_cast<const float*>(Read<uintptr_t>(group + kGroupVertices));
    if (!indices || !vertices || triangles > kMostTriangles)
        return true;
    for (uint32_t i = 0; i < triangles; ++i)
    {
        HullTriangle triangle;
        bool inside = true;
        for (int corner = 0; corner < 3; ++corner)
        {
            const uint32_t index = indices[i * 3 + corner];
            inside = inside && index < vertexCount;
            if (inside)
                std::memcpy(triangle.corners[corner], vertices + index * 3, sizeof(triangle.corners[corner]));
        }
        if (inside)
            builder.Add(triangle);
    }
    return true;
}

bool AddHull(uintptr_t mapObject, float waterline, HullOutlineBuilder& builder)
{
    __try
    {
        const uint32_t groups = Read<uint32_t>(mapObject + kMapObjectGroupCount);
        bool complete = groups > 0 && groups <= kMostGroups;
        for (uint32_t i = 0; complete && i < groups; ++i)
            complete = AddGroupUnsafe(Read<uintptr_t>(mapObject + kMapObjectGroups + i * sizeof(uint32_t)), waterline,
                                      builder);
        return complete;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

const HullOutline* OutlineOf(const NativeShip& ship)
{
    static std::vector<SeenHull> seen;
    const float waterline = ShipWaterline(ship.localToWorld);
    for (const SeenHull& hull : seen)
        if (hull.mapObject == ship.mapObject && std::fabs(hull.waterline - waterline) <= kSameWaterline)
            return &hull.outline;
    HullOutlineBuilder builder(ship.bounds, ship.bounds + 3, waterline);
    if (!AddHull(ship.mapObject, waterline, builder))
        return nullptr;
    if (seen.size() >= kMostSeenHulls)
        seen.erase(seen.begin());
    seen.push_back({ship.mapObject, waterline, builder.Finish()});
    const HullOutline& outline = seen.back().outline;
    VF_LOG_INFO("water: a ship's hull, %.0f yd long and %.0f yd wide at the waterline%s",
                outline.along[1] - outline.along[0],
                2.0f * *std::max_element(outline.halfBeams, outline.halfBeams + kHullSections),
                outline.found ? "" : "; it leaves no wake");
    return &outline;
}

bool FloatsOnTheSea(const NativeShip& ship)
{
    const float waterline = ShipWaterline(ship.localToWorld);
    return ship.bounds[2] < waterline && ship.bounds[5] > waterline;
}

double SquaredDistance(const NativeShip& ship, const float centre[3])
{
    return std::pow(static_cast<double>(ship.localToWorld[12]) - centre[0], 2.0) +
           std::pow(static_cast<double>(ship.localToWorld[13]) - centre[1], 2.0);
}
}

HullOutlineBuilder::HullOutlineBuilder(const float* boundsLow, const float* boundsHigh, float waterline)
    : m_waterline(waterline)
{
    m_outline.lengthIsX = boundsHigh[0] - boundsLow[0] >= boundsHigh[1] - boundsLow[1];
    const int axis = m_outline.lengthIsX ? 0 : 1;
    m_outline.along[0] = boundsLow[axis];
    m_outline.along[1] = boundsHigh[axis];
    std::fill(std::begin(m_low), std::end(m_low), kNothingYet);
    std::fill(std::begin(m_high), std::end(m_high), -kNothingYet);
}

void HullOutlineBuilder::Widen(float along, float across)
{
    const float share = (along - m_outline.along[0]) / (m_outline.along[1] - m_outline.along[0]);
    const int section = std::clamp(static_cast<int>(share * kHullSections), 0, kHullSections - 1);
    m_low[section] = std::min(m_low[section], across);
    m_high[section] = std::max(m_high[section], across);
}

void HullOutlineBuilder::Add(const HullTriangle& triangle)
{
    float cut[2][2] = {};
    int cuts = 0;
    for (int edge = 0; edge < 3 && cuts < 2; ++edge)
    {
        const float* from = triangle.corners[edge];
        const float* to = triangle.corners[(edge + 1) % 3];
        const float above = from[2] - m_waterline;
        const float next = to[2] - m_waterline;
        if ((above < 0.0f) == (next < 0.0f))
            continue;
        const float share = above / (above - next);
        cut[cuts][0] = from[0] + share * (to[0] - from[0]);
        cut[cuts][1] = from[1] + share * (to[1] - from[1]);
        ++cuts;
    }
    if (cuts < 2)
        return;
    const int along = m_outline.lengthIsX ? 0 : 1;
    const float sectionLength = (m_outline.along[1] - m_outline.along[0]) / kHullSections;
    const int samples = std::max(kEdgeSamples, static_cast<int>(2.0f * std::fabs(cut[1][along] - cut[0][along]) /
                                                                sectionLength));
    for (int i = 0; i <= samples; ++i)
    {
        const float share = static_cast<float>(i) / samples;
        Widen(cut[0][along] + share * (cut[1][along] - cut[0][along]),
              cut[0][1 - along] + share * (cut[1][1 - along] - cut[0][1 - along]));
    }
}

HullOutline HullOutlineBuilder::Finish() const
{
    HullOutline outline = m_outline;
    for (int i = 0; i < kHullSections; ++i)
    {
        if (m_high[i] < m_low[i])
            continue;
        outline.middles[i] = 0.5f * (m_low[i] + m_high[i]);
        outline.halfBeams[i] = 0.5f * (m_high[i] - m_low[i]);
        outline.found = outline.found || outline.halfBeams[i] > kNarrowestHull;
    }
    return outline;
}

float ShipWaterline(const float* localToWorld)
{
    return localToWorld[10] > kUprightRise ? (kShipSeaLevel - localToWorld[14]) / localToWorld[10]
                                            : std::numeric_limits<float>::infinity();
}

ShipFootprint FootprintOf(const WaterShip& ship)
{
    ShipFootprint footprint;
    int first = kHullSections;
    int last = -1;
    for (int i = 0; i < kHullSections; ++i)
    {
        if (ship.halfBeams[i] <= 0.0f)
            continue;
        first = std::min(first, i);
        last = i;
        footprint.halfBeam = std::max(footprint.halfBeam, ship.halfBeams[i]);
    }
    if (last <= first)
        return {};
    const float along[2] = {ship.sections[last][0] - ship.sections[first][0],
                            ship.sections[last][1] - ship.sections[first][1]};
    const float length = std::hypot(along[0], along[1]);
    for (int axis = 0; axis < 2; ++axis)
    {
        footprint.centre[axis] = 0.5f * (ship.sections[first][axis] + ship.sections[last][axis]);
        footprint.forward[axis] = along[axis] / length;
    }
    footprint.halfLength = 0.5f * length * static_cast<float>(last - first + 1) / static_cast<float>(last - first);
    return footprint;
}

WaterShip PlacedShip(uint64_t guid, float speed, const HullOutline& outline, const float* localToWorld)
{
    WaterShip ship;
    ship.guid = guid;
    ship.speed = speed;
    const float waterline = ShipWaterline(localToWorld);
    for (int i = 0; i < kHullSections; ++i)
    {
        const float along =
            outline.along[0] + (outline.along[1] - outline.along[0]) * (static_cast<float>(i) + 0.5f) / kHullSections;
        const float x = outline.lengthIsX ? along : outline.middles[i];
        const float y = outline.lengthIsX ? outline.middles[i] : along;
        for (int axis = 0; axis < 2; ++axis)
            ship.sections[i][axis] = x * localToWorld[axis] + y * localToWorld[4 + axis] +
                                     waterline * localToWorld[8 + axis] + localToWorld[12 + axis];
        ship.halfBeams[i] = outline.halfBeams[i];
    }
    return ship;
}

namespace engine
{
bool WaterShipsReadable(const ClientCodeView& code)
{
    for (const ClientCodeGuard& guard : kShipLayout)
        if (!ClientGuardMatches(code, guard))
        {
            VF_LOG_ERROR("water: the client's %s at 0x%08X differs from the 12340 client; ships leave no wake",
                         guard.name, static_cast<unsigned>(guard.address));
            return false;
        }
    return true;
}

void CaptureWaterShips(const float centre[3], float range, WaterShipFrame& out)
{
    out = {};
    static const bool readable = WaterShipsReadable(ClientCodeView());
    if (!readable)
        return;
    NativeShip native[kMostNativeShips];
    const uint32_t count = ReadShips(native, kMostNativeShips);
    std::sort(native, native + count, [centre](const NativeShip& a, const NativeShip& b) {
        return SquaredDistance(a, centre) < SquaredDistance(b, centre);
    });
    for (uint32_t i = 0; i < count && out.count < kMaxWaterShips; ++i)
    {
        if (SquaredDistance(native[i], centre) > static_cast<double>(range) * range || !FloatsOnTheSea(native[i]))
            continue;
        const HullOutline* outline = OutlineOf(native[i]);
        if (outline && outline->found)
            out.ships[out.count++] = PlacedShip(native[i].guid, native[i].speed, *outline, native[i].localToWorld);
    }
}
}
