#pragma once

#include <cstdint>
#include <functional>
#include <vector>

constexpr int kShelterCells = 160;
constexpr float kShelterReach = 0.5f * kShelterCells - 2.0f;
constexpr int kShelterChannels = 4;

using SurfaceQuery = std::function<bool(const float* position, float& top)>;

class RainShelter
{
public:
    RainShelter();

    void Update(int map, const float* camera, unsigned mostQueries, const SurfaceQuery& query,
                const std::function<bool()>& outOfTime);
    void Clear();

    float KnownShare() const { return m_knownShare; }
    bool TopAt(float x, float y, float& top) const;
    float PuddleAt(float x, float y, float wetness) const;
    void FillTexels(float* texels, int floatsPerRow);
    unsigned Serial() const { return m_serial; }

private:
    struct Cell
    {
        int x = 0;
        int y = 0;
        bool known = false;
        bool poolDue = false;
        float top = 0.0f;
        float pool = 0.0f;
        float shape = 0.0f;
    };

    struct Offset
    {
        int16_t x;
        int16_t y;
    };

    int Slot(int x, int y) const;
    bool Holds(int x, int y) const;
    bool Ask(int x, int y, float height, const SurfaceQuery& query);
    unsigned AskForMissing(float height, unsigned most, const SurfaceQuery& query,
                           const std::function<bool()>& outOfTime);
    void AskAgain(float height, unsigned most, const SurfaceQuery& query, const std::function<bool()>& outOfTime);
    void RecomputePoolsAround(int x, int y);
    float PoolAt(int x, int y) const;
    void CountKnown();

    std::vector<Cell> m_cells;
    std::vector<Offset> m_nearestFirst;
    size_t m_missing = 0;
    size_t m_again = 0;
    int m_map = -1;
    int m_centre[2] = {};
    unsigned m_serial = 0;
    float m_knownShare = 0.0f;
};
