#include "rain_shelter.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr unsigned kQueriesBetweenClockReads = 8;
constexpr unsigned kAskedAgainPerFrame = 2;
constexpr float kChangedTop = 0.02f;
constexpr int kPoolNeighbours = 3;
constexpr float kLevelGround = 0.10f;
constexpr float kSteepGround = 0.35f;
constexpr float kDeepDent = 0.35f;
constexpr float kAnotherSurface = 1.2f;
constexpr float kPoolOnLevelGround = 0.45f;
constexpr double kWidePuddles = 0.17;
constexpr double kNarrowPuddles = 0.53;
constexpr float kWideShare = 0.65f;
constexpr float kPoolWeight = 0.9f;
constexpr float kPuddleEdge = 0.1f;

int CellOf(float coordinate)
{
    return static_cast<int>(std::floor(coordinate));
}

int Wrapped(int cell)
{
    const int rest = cell % kShelterCells;
    return rest < 0 ? rest + kShelterCells : rest;
}

float SmoothStep(float low, float high, float value)
{
    const float share = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return share * share * (3.0f - 2.0f * share);
}

float Scattered(int x, int y)
{
    uint32_t bits = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(y) * 0xD8163841u;
    bits = (bits ^ (bits >> 13)) * 0x5BD1E995u;
    bits ^= bits >> 15;
    return (bits & 0xFFFF) / 65535.0f;
}

float Noise(double x, double y)
{
    const int cell[2] = {static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y))};
    const float across = SmoothStep(0.0f, 1.0f, static_cast<float>(x - cell[0]));
    const float up = SmoothStep(0.0f, 1.0f, static_cast<float>(y - cell[1]));
    const float low = Scattered(cell[0], cell[1]) * (1.0f - across) + Scattered(cell[0] + 1, cell[1]) * across;
    const float high = Scattered(cell[0], cell[1] + 1) * (1.0f - across) +
                       Scattered(cell[0] + 1, cell[1] + 1) * across;
    return low * (1.0f - up) + high * up;
}

float PuddleShape(int x, int y)
{
    const double place[2] = {x + 0.5, y + 0.5};
    return kWideShare * Noise(place[0] * kWidePuddles, place[1] * kWidePuddles) +
           (1.0f - kWideShare) * Noise(place[0] * kNarrowPuddles + 17.0, place[1] * kNarrowPuddles + 17.0);
}
}

RainShelter::RainShelter() : m_cells(kShelterCells * kShelterCells)
{
    const int reach = static_cast<int>(kShelterReach);
    for (int y = -reach; y <= reach; ++y)
        for (int x = -reach; x <= reach; ++x)
            if (x * x + y * y <= reach * reach)
                m_nearestFirst.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y)});
    std::stable_sort(m_nearestFirst.begin(), m_nearestFirst.end(), [](const Offset& a, const Offset& b) {
        return a.x * a.x + a.y * a.y < b.x * b.x + b.y * b.y;
    });
}

void RainShelter::Clear()
{
    for (Cell& cell : m_cells)
        cell.known = false;
    m_missing = 0;
    m_again = 0;
    m_knownShare = 0.0f;
    ++m_serial;
}

int RainShelter::Slot(int x, int y) const
{
    return Wrapped(y) * kShelterCells + Wrapped(x);
}

bool RainShelter::Holds(int x, int y) const
{
    const Cell& cell = m_cells[Slot(x, y)];
    return cell.known && cell.x == x && cell.y == y;
}

bool RainShelter::Ask(int x, int y, float height, const SurfaceQuery& query)
{
    const float position[3] = {x + 0.5f, y + 0.5f, height};
    float top = 0.0f;
    if (!query(position, top) || !std::isfinite(top))
        return false;
    Cell& cell = m_cells[Slot(x, y)];
    if (Holds(x, y) && std::fabs(cell.top - top) <= kChangedTop)
        return true;
    cell = {x, y, true, true, top, 0.0f, PuddleShape(x, y)};
    RecomputePoolsAround(x, y);
    ++m_serial;
    return true;
}

unsigned RainShelter::AskForMissing(float height, unsigned most, const SurfaceQuery& query,
                                    const std::function<bool()>& outOfTime)
{
    unsigned asked = 0;
    while (m_missing < m_nearestFirst.size() && asked < most)
    {
        const Offset& offset = m_nearestFirst[m_missing++];
        const int x = m_centre[0] + offset.x;
        const int y = m_centre[1] + offset.y;
        if (Holds(x, y))
            continue;
        Ask(x, y, height, query);
        if (++asked % kQueriesBetweenClockReads == 0 && outOfTime())
            break;
    }
    return asked;
}

void RainShelter::AskAgain(float height, unsigned most, const SurfaceQuery& query,
                           const std::function<bool()>& outOfTime)
{
    for (unsigned asked = 0; asked < most;)
    {
        const Offset& offset = m_nearestFirst[m_again];
        m_again = (m_again + 1) % m_nearestFirst.size();
        Ask(m_centre[0] + offset.x, m_centre[1] + offset.y, height, query);
        if (++asked % kQueriesBetweenClockReads == 0 && outOfTime())
            return;
    }
}

void RainShelter::Update(int map, const float* camera, unsigned mostQueries, const SurfaceQuery& query,
                         const std::function<bool()>& outOfTime)
{
    if (map != m_map)
        Clear();
    m_map = map;
    const int centre[2] = {CellOf(camera[0]), CellOf(camera[1])};
    if (centre[0] != m_centre[0] || centre[1] != m_centre[1])
        m_missing = 0;
    m_centre[0] = centre[0];
    m_centre[1] = centre[1];
    if (AskForMissing(camera[2], mostQueries, query, outOfTime) == 0)
        AskAgain(camera[2], std::min(mostQueries, kAskedAgainPerFrame), query, outOfTime);
}

void RainShelter::CountKnown()
{
    size_t known = 0;
    for (const Offset& offset : m_nearestFirst)
        known += Holds(m_centre[0] + offset.x, m_centre[1] + offset.y) ? 1 : 0;
    m_knownShare = static_cast<float>(known) / m_nearestFirst.size();
}

void RainShelter::RecomputePoolsAround(int x, int y)
{
    for (int dy = -kPoolNeighbours; dy <= kPoolNeighbours; ++dy)
        for (int dx = -kPoolNeighbours; dx <= kPoolNeighbours; ++dx)
            if (Holds(x + dx, y + dy))
                m_cells[Slot(x + dx, y + dy)].poolDue = true;
}

bool RainShelter::TopAt(float x, float y, float& top) const
{
    const int cell[2] = {CellOf(x), CellOf(y)};
    if (!Holds(cell[0], cell[1]))
        return false;
    top = m_cells[Slot(cell[0], cell[1])].top;
    return true;
}

float RainShelter::PoolAt(int x, int y) const
{
    const float top = m_cells[Slot(x, y)].top;
    float steepest = 0.0f;
    float sum = 0.0f;
    int count = 0;
    for (int dy = -kPoolNeighbours; dy <= kPoolNeighbours; ++dy)
        for (int dx = -kPoolNeighbours; dx <= kPoolNeighbours; ++dx)
        {
            if (!Holds(x + dx, y + dy))
                continue;
            const float other = m_cells[Slot(x + dx, y + dy)].top;
            if (std::fabs(other - top) > kAnotherSurface)
                continue;
            sum += other;
            ++count;
            if (std::abs(dx) + std::abs(dy) == 1)
                steepest = std::max(steepest, std::fabs(other - top));
        }
    const float dent = SmoothStep(0.0f, kDeepDent, std::min(sum / count - top, kDeepDent));
    const float level = 1.0f - SmoothStep(kLevelGround, kSteepGround, steepest);
    return level * (kPoolOnLevelGround + (1.0f - kPoolOnLevelGround) * dent);
}

float RainShelter::PuddleAt(float x, float y, float wetness) const
{
    const int cell[2] = {CellOf(x), CellOf(y)};
    const float inCell[2] = {x - cell[0], y - cell[1]};
    float weights[2][3];
    for (int axis = 0; axis < 2; ++axis)
    {
        weights[axis][0] = 0.5f * (1.0f - inCell[axis]) * (1.0f - inCell[axis]);
        weights[axis][2] = 0.5f * inCell[axis] * inCell[axis];
        weights[axis][1] = 1.0f - weights[axis][0] - weights[axis][2];
    }
    float pool = 0.0f;
    float shape = 0.0f;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
        {
            if (!Holds(cell[0] + dx, cell[1] + dy))
                return 0.0f;
            const Cell& beside = m_cells[Slot(cell[0] + dx, cell[1] + dy)];
            const float weight = weights[0][dx + 1] * weights[1][dy + 1];
            pool += beside.pool * weight;
            shape += beside.shape * weight;
        }
    const float edge = 0.8f - 0.2f * SmoothStep(0.4f, 1.0f, wetness);
    return SmoothStep(edge, edge + kPuddleEdge, shape + kPoolWeight * (pool - 0.45f)) *
           SmoothStep(0.0f, 0.2f, pool) * SmoothStep(0.35f, 0.8f, wetness);
}

void RainShelter::FillTexels(float* texels, int floatsPerRow)
{
    CountKnown();
    for (int row = 0; row < kShelterCells; ++row)
        for (int column = 0; column < kShelterCells; ++column)
        {
            Cell& cell = m_cells[row * kShelterCells + column];
            float* texel = texels + row * floatsPerRow + column * kShelterChannels;
            const bool inReach = std::abs(cell.x - m_centre[0]) < kShelterCells / 2 &&
                                 std::abs(cell.y - m_centre[1]) < kShelterCells / 2;
            const bool known = cell.known && inReach;
            if (known && cell.poolDue)
                cell.pool = PoolAt(cell.x, cell.y);
            cell.poolDue = cell.poolDue && !known;
            texel[0] = known ? cell.top : 0.0f;
            texel[1] = known ? cell.pool : 0.0f;
            texel[2] = known ? 1.0f : 0.0f;
            texel[3] = known ? cell.shape : 0.0f;
        }
}
