#include "mirror_sight.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kSameWaterYards = 2.0f;
constexpr float kFootOverTheWaterYards = 4.0f;
constexpr float kLeastRiseOverTheWaterYards = 1.0f;
constexpr float kLeastWaterViewDepth = 0.2f;
constexpr float kMarginAcross = 0.25f;
constexpr float kMarginUp = 0.5f;
constexpr float kLeastPixelsAcross = 3.0f;
constexpr float kModelsLeastPixelsAcross = 8.0f;
constexpr float kMirrorRows = 540.0f;
constexpr int kCorners = 4;
constexpr float kFarthestReachYards = 10000.0f;
constexpr float kInPlace[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
constexpr uint16_t kSmallBlendTextureWanted = 0x10;

struct Clip
{
    float x;
    float y;
    float w;
};

Clip ClipOf(const float (&toClip)[16], const float* p)
{
    return {p[0] * toClip[0] + p[1] * toClip[4] + p[2] * toClip[8] + toClip[12],
            p[0] * toClip[1] + p[1] * toClip[5] + p[2] * toClip[9] + toClip[13],
            p[0] * toClip[3] + p[1] * toClip[7] + p[2] * toClip[11] + toClip[15]};
}

void ToClip(const float* view, const float* projection, float (&out)[16])
{
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
        {
            out[row * 4 + column] = 0.0f;
            for (int k = 0; k < 4; ++k)
                out[row * 4 + column] += view[row * 4 + k] * projection[k * 4 + column];
        }
}

void Widen(NdcWindow& window, const Clip& at)
{
    const float ndc[2] = {at.x / at.w, at.y / at.w};
    for (int axis = 0; axis < 2; ++axis)
    {
        window.low[axis] = std::min(window.low[axis], ndc[axis]);
        window.high[axis] = std::max(window.high[axis], ndc[axis]);
    }
}

void WidenByEdge(NdcWindow& window, const Clip& from, const Clip& to)
{
    const bool fromSeen = from.w >= kLeastWaterViewDepth;
    if (fromSeen)
        Widen(window, from);
    if (fromSeen == (to.w >= kLeastWaterViewDepth))
        return;
    const float share = (kLeastWaterViewDepth - from.w) / (to.w - from.w);
    Widen(window, {from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share, kLeastWaterViewDepth});
}

void Normalise(float (&plane)[4])
{
    const float length = std::sqrt(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
    for (float& value : plane)
        value = length > 0.0f ? value / length : 0.0f;
}
}

bool BuildingAtTheWater(const std::vector<WaterBox>& buildings, const std::vector<WaterBox>& waters,
                        const float* camera, float reachYards)
{
    return std::any_of(buildings.begin(), buildings.end(), [&](const WaterBox& building) {
        const float* b = building.box;
        const float across[2] = {camera[0] - std::clamp(camera[0], b[0], b[3]),
                                 camera[1] - std::clamp(camera[1], b[1], b[4])};
        if (across[0] * across[0] + across[1] * across[1] > reachYards * reachYards)
            return false;
        return std::any_of(waters.begin(), waters.end(), [b](const WaterBox& water) {
            const float* w = water.box;
            const float height = 0.5f * (w[2] + w[5]);
            return b[0] < w[3] && w[0] < b[3] && b[1] < w[4] && w[1] < b[4] &&
                   b[2] < height + kFootOverTheWaterYards && b[5] > height + kLeastRiseOverTheWaterYards;
        });
    });
}

NdcWindow WindowOfTheWater(const MirrorView& mirrored, const float* camera, const std::vector<WaterBox>& waters)
{
    float toClip[16];
    ToClip(mirrored.view, mirrored.projection, toClip);
    NdcWindow window;
    for (const WaterBox& water : waters)
    {
        const float* box = water.box;
        if (std::fabs(0.5f * (box[2] + box[5]) - mirrored.planeHeight) > kSameWaterYards)
            continue;
        const float height = mirrored.planeHeight - camera[2];
        const float corners[kCorners][3] = {{box[0] - camera[0], box[1] - camera[1], height},
                                            {box[3] - camera[0], box[1] - camera[1], height},
                                            {box[3] - camera[0], box[4] - camera[1], height},
                                            {box[0] - camera[0], box[4] - camera[1], height}};
        for (int i = 0; i < kCorners; ++i)
            WidenByEdge(window, ClipOf(toClip, corners[i]), ClipOf(toClip, corners[(i + 1) % kCorners]));
    }
    for (int axis = 0; axis < 2; ++axis)
    {
        window.low[axis] = std::clamp(window.low[axis], -1.0f, 1.0f);
        window.high[axis] = std::clamp(window.high[axis], -1.0f, 1.0f);
    }
    return window;
}

bool ReflectedReach::LargeEnough(float squaredDistance, float size, MirroredThing thing) const
{
    const float least =
        leastSizePerYard * (thing == MirroredThing::Model ? kModelsLeastPixelsAcross : kLeastPixelsAcross);
    return size * size >= squaredDistance * least * least;
}

bool ReflectedReach::Veiled(float squaredDistance, float size, float top) const
{
    const float from = veil.HidesFrom(top);
    return from < kFarthestReachYards && squaredDistance > (from + size) * (from + size);
}

bool ReflectedReach::Shows(const float* centre, float size, float top, MirroredThing thing) const
{
    float squaredDistance = 0.0f;
    for (int axis = 0; axis < 3; ++axis)
        squaredDistance += (centre[axis] - camera[axis]) * (centre[axis] - camera[axis]);
    return top > waterHeight && LargeEnough(squaredDistance, size, thing) && !Veiled(squaredDistance, size, top);
}

void MirrorSight::PlaceSides(const float (&toClip)[16], const float (&low)[2], const float (&high)[2])
{
    for (int row = 0; row < 4; ++row)
    {
        const float depth = toClip[row * 4 + 3];
        for (int axis = 0; axis < 2; ++axis)
        {
            const float side = toClip[row * 4 + axis];
            m_planes[axis * 2][row] = side - low[axis] * depth;
            m_planes[axis * 2 + 1][row] = high[axis] * depth - side;
        }
        m_planes[4][row] = depth;
    }
}

void MirrorSight::Look(const MirrorView& mirrored, const float* camera, const NdcWindow& window, const FogVeil& veil)
{
    float toClip[16];
    ToClip(mirrored.view, mirrored.projection, toClip);
    const float low[2] = {std::max(window.low[0] - kMarginAcross, -1.0f), std::max(window.low[1] - kMarginUp, -1.0f)};
    const float high[2] = {std::min(window.high[0] + kMarginAcross, 1.0f), std::min(window.high[1] + kMarginUp, 1.0f)};
    PlaceSides(toClip, low, high);
    const float aboveTheWater[4] = {0.0f, 0.0f, 1.0f, camera[2] - mirrored.planeHeight};
    std::copy_n(aboveTheWater, 4, m_planes[5]);
    for (float(&plane)[4] : m_planes)
        Normalise(plane);
    std::copy_n(camera, 3, m_reach.camera);
    const float rowsPerSlope = 0.5f * kMirrorRows * std::fabs(mirrored.projection[5]);
    m_reach.leastSizePerYard = rowsPerSlope > 0.0f ? 0.5f / rowsPerSlope : 0.0f;
    m_reach.waterHeight = mirrored.planeHeight;
    m_reach.veil = veil;
}

void MirrorSight::LookThroughTheCamera(const float* cameraRelativeView, const float* d3dProjection,
                                       const float* camera)
{
    float toClip[16];
    ToClip(cameraRelativeView, d3dProjection, toClip);
    PlaceSides(toClip, {-1.0f, -1.0f}, {1.0f, 1.0f});
    std::fill(std::begin(m_planes[5]), std::end(m_planes[5]), 0.0f);
    for (float(&plane)[4] : m_planes)
        Normalise(plane);
    m_reach = {};
    std::copy_n(camera, 3, m_reach.camera);
}

bool MirrorSight::Sees(const float* fromCamera, const float (&reach)[kPlanes], float size, float top,
                       MirroredThing thing) const
{
    for (int i = 0; i < kPlanes; ++i)
    {
        const float* plane = m_planes[i];
        if (fromCamera[0] * plane[0] + fromCamera[1] * plane[1] + fromCamera[2] * plane[2] + plane[3] < -reach[i])
            return false;
    }
    const float squaredDistance =
        fromCamera[0] * fromCamera[0] + fromCamera[1] * fromCamera[1] + fromCamera[2] * fromCamera[2];
    return m_reach.LargeEnough(squaredDistance, size, thing) && !m_reach.Veiled(squaredDistance, size, top);
}

bool MirrorSight::SeesSphere(const float* centre, float radius, MirroredThing thing) const
{
    const float* camera = m_reach.camera;
    const float fromCamera[3] = {centre[0] - camera[0], centre[1] - camera[1], centre[2] - camera[2]};
    float reach[kPlanes];
    std::fill(std::begin(reach), std::end(reach), radius);
    return Sees(fromCamera, reach, radius, centre[2] + radius, thing);
}

bool MirrorSight::SeesWorldBox(const float* box) const
{
    return SeesBox(box, kInPlace);
}

bool MirrorSight::SeesBox(const float* localBox, const float* localToWorld) const
{
    float middle[3];
    float half[3];
    for (int axis = 0; axis < 3; ++axis)
    {
        middle[axis] = 0.5f * (localBox[axis] + localBox[axis + 3]);
        half[axis] = 0.5f * std::fabs(localBox[axis + 3] - localBox[axis]);
    }
    float fromCamera[3];
    float sides[3][3];
    float squaredSize = 0.0f;
    for (int axis = 0; axis < 3; ++axis)
    {
        fromCamera[axis] = localToWorld[12 + axis] - m_reach.camera[axis];
        for (int row = 0; row < 3; ++row)
        {
            fromCamera[axis] += middle[row] * localToWorld[row * 4 + axis];
            sides[row][axis] = half[row] * localToWorld[row * 4 + axis];
            squaredSize += sides[row][axis] * sides[row][axis];
        }
    }
    float reach[kPlanes] = {};
    for (int i = 0; i < kPlanes; ++i)
        for (const float(&side)[3] : sides)
            reach[i] += std::fabs(side[0] * m_planes[i][0] + side[1] * m_planes[i][1] + side[2] * m_planes[i][2]);
    const float rise = std::fabs(sides[0][2]) + std::fabs(sides[1][2]) + std::fabs(sides[2][2]);
    return Sees(fromCamera, reach, std::sqrt(squaredSize), m_reach.camera[2] + fromCamera[2] + rise,
                MirroredThing::World);
}

namespace
{
struct ElementRun
{
    uint32_t first;
    uint32_t end;
    bool merging;
    bool seen;
};

void AppendRun(const uint32_t* indices, const ElementRun& run, std::vector<uint32_t>& kept)
{
    kept.insert(kept.end(), indices + run.first, indices + run.end);
}
}

uint16_t GroundFlagsAfterTheMirror(uint16_t before, uint16_t after)
{
    return static_cast<uint16_t>(after | (before & kSmallBlendTextureWanted));
}

uint16_t GroundFlagsLeftOutOfTheView(uint16_t flags)
{
    return static_cast<uint16_t>(flags & ~kSmallBlendTextureWanted);
}

void KeepSeenElements(const MirroredElement* inListOrder, const uint32_t* indices, uint32_t count,
                      std::vector<uint32_t>& kept)
{
    std::vector<ElementRun> runs;
    for (uint32_t i = 0; i < count;)
    {
        const uint32_t size = std::max(inListOrder[i].groupSize, 1u);
        ElementRun run = {i, size < count - i ? i + size : count, inListOrder[i].merging, false};
        while (run.merging && run.end < count && inListOrder[run.end].merging)
            ++run.end;
        for (uint32_t member = run.first; member < run.end; ++member)
            run.seen = run.seen || inListOrder[member].seen;
        runs.push_back(run);
        i = run.end;
    }
    kept.clear();
    bool lastKeptMerges = false;
    for (size_t i = 0; i < runs.size(); ++i)
    {
        if (!runs[i].seen)
            continue;
        if (runs[i].merging && lastKeptMerges && !runs[i - 1].seen)
            AppendRun(indices, runs[i - 1], kept);
        AppendRun(indices, runs[i], kept);
        lastKeptMerges = runs[i].merging;
    }
}
