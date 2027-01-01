#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

constexpr int kFarShadowVertices = 128;
constexpr float kFarShadowView = 1100.0f;

struct FarShadowVertex
{
    float top;
    float distance;
};

class FarShadow
{
public:
    using HeightQuery = float (*)(int row, int column);

    bool Update(uintptr_t land, const float* camera, const float* toLight, HeightQuery height);
    void Forget() { m_known = false; }

    const FarShadowVertex* Vertices() const { return m_shadow.data(); }
    bool ReachesTheView() const { return m_reachesTheView; }
    unsigned Serial() const { return m_serial; }
    void PlaceOf(const float* position, float (&place)[2]) const;

private:
    void Gather(HeightQuery height);
    FarShadowVertex Hiding(size_t vertex) const;
    void Sweep(const float* toLight);
    void LookForShade(const float* camera);

    std::vector<float> m_heights;
    std::vector<FarShadowVertex> m_shadow;
    int m_first[2] = {};
    float m_toLight[3] = {};
    uintptr_t m_land = 0;
    unsigned m_serial = 0;
    bool m_known = false;
    bool m_reachesTheView = false;
};
