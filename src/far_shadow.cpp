#include "far_shadow.h"

#include "engine_far_land.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int kVerticesBeforeMoving = 8;
constexpr float kLeastTurnOfTheLight = 0.001f;
constexpr float kLowestLight = 0.05f;
constexpr float kLeastAcross = 1.0e-3f;
constexpr float kNothingAbove = -1.0e4f;
constexpr float kLeastDeepShade = 8.0f;

float VertexOf(float coordinate)
{
    return (kFarLandEdge - coordinate) / kFarLandStep;
}

size_t Index(int row, int column)
{
    return static_cast<size_t>(row) * kFarShadowVertices + column;
}

float Mix(float a, float b, float share)
{
    return a + (b - a) * share;
}
}

void FarShadow::PlaceOf(const float* position, float (&place)[2]) const
{
    for (int axis = 0; axis < 2; ++axis)
        place[axis] = VertexOf(position[axis]) - static_cast<float>(m_first[axis]);
}

bool FarShadow::Update(uintptr_t land, const float* camera, const float* toLight, HeightQuery height)
{
    float turned = 0.0f;
    for (int axis = 0; axis < 3; ++axis)
        turned = std::max(turned, std::fabs(toLight[axis] - m_toLight[axis]));
    bool moved = !m_known || land != m_land;
    int first[2];
    for (int axis = 0; axis < 2; ++axis)
    {
        first[axis] = static_cast<int>(std::floor(VertexOf(camera[axis]))) - kFarShadowVertices / 2;
        moved |= std::abs(first[axis] - m_first[axis]) >= kVerticesBeforeMoving;
    }
    if (!moved && turned < kLeastTurnOfTheLight)
        return false;
    if (moved)
    {
        std::copy_n(first, 2, m_first);
        m_land = land;
        Gather(height);
    }
    std::copy_n(toLight, 3, m_toLight);
    m_known = true;
    Sweep(toLight);
    LookForShade(camera);
    ++m_serial;
    return true;
}

void FarShadow::Gather(HeightQuery height)
{
    m_heights.resize(Index(kFarShadowVertices, 0));
    for (int row = 0; row < kFarShadowVertices; ++row)
        for (int column = 0; column < kFarShadowVertices; ++column)
            m_heights[Index(row, column)] = height(m_first[0] + row, m_first[1] + column);
}

FarShadowVertex FarShadow::Hiding(size_t vertex) const
{
    const float land = m_heights[vertex];
    return land >= m_shadow[vertex].top ? FarShadowVertex{land, 0.0f} : m_shadow[vertex];
}

void FarShadow::Sweep(const float* toLight)
{
    m_shadow.assign(m_heights.size(), {kNothingAbove, 0.0f});
    const float across = std::hypot(toLight[0], toLight[1]);
    if (toLight[2] < kLowestLight || across < kLeastAcross)
        return;
    const float fall = toLight[2] / across;
    const float towards[2] = {-toLight[0] / across, -toLight[1] / across};
    const int major = std::fabs(towards[0]) >= std::fabs(towards[1]) ? 0 : 1;
    const float perStep = 1.0f / std::fabs(towards[major]);
    const float yards = perStep * kFarLandStep;
    const float sideways = towards[1 - major] * perStep;
    const int ahead = towards[major] > 0.0f ? 1 : -1;
    const auto at = [&](int along, int beside) { return major == 0 ? Index(along, beside) : Index(beside, along); };
    const int last = kFarShadowVertices - 1;
    for (int step = 1; step <= last; ++step)
    {
        const int along = ahead > 0 ? last - step : step;
        for (int beside = 0; beside <= last; ++beside)
        {
            const float from = std::clamp(beside + sideways, 0.0f, static_cast<float>(last));
            const int near = std::min(static_cast<int>(from), last - 1);
            const float share = from - static_cast<float>(near);
            const size_t a = at(along + ahead, near);
            const size_t b = at(along + ahead, near + 1);
            const FarShadowVertex one = Hiding(a);
            const FarShadowVertex other = Hiding(b);
            m_shadow[at(along, beside)] = {Mix(one.top, other.top, share) - yards * fall,
                                           Mix(one.distance, other.distance, share) + yards};
        }
    }
}

void FarShadow::LookForShade(const float* camera)
{
    float centre[2];
    PlaceOf(camera, centre);
    const float reach = kFarShadowView / kFarLandStep;
    m_reachesTheView = false;
    for (int row = 0; row < kFarShadowVertices && !m_reachesTheView; ++row)
        for (int column = 0; column < kFarShadowVertices; ++column)
            if (std::hypot(row - centre[0], column - centre[1]) < reach &&
                m_shadow[Index(row, column)].top > m_heights[Index(row, column)] + kLeastDeepShade)
            {
                m_reachesTheView = true;
                break;
            }
}
