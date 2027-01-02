#pragma once

#include <d3d9.h>

constexpr float kWaterTooSmallForTheMirror = 0.02f;
constexpr float kWaterLargeEnoughForTheMirror = 0.03f;
constexpr float kHardlyAnyWater = 0.002f;
constexpr int kSmallWaterFramesBeforeTheMirrorRests = 20;
constexpr int kFramesToFadeTheMirror = 30;
constexpr int kFramesOnTheSameWaves = 3;

class WaterInView
{
public:
    void Note(float share);
    void TellOfBuildings(bool atTheWater) { m_buildings = atTheWater; }
    bool BuildingsAtTheWater() const { return m_buildings; }
    void Forget();
    float Share() const { return m_share; }
    bool MirrorRests() const { return m_rests && m_shownFrames == 0; }
    bool HardlyAny() const { return MirrorRests() && m_hardlyAnyFrames == kSmallWaterFramesBeforeTheMirrorRests; }
    float MirrorPresence() const { return static_cast<float>(m_shownFrames) / kFramesToFadeTheMirror; }

private:
    float m_share = 1.0f;
    int m_smallFrames = 0;
    int m_hardlyAnyFrames = 0;
    int m_shownFrames = kFramesToFadeTheMirror;
    bool m_rests = false;
    bool m_buildings = true;
};

class WaterSight
{
public:
    ~WaterSight() { Release(); }

    void Release();
    void Begin(IDirect3DDevice9* dev, float samples);
    void End();
    const WaterInView& Seen() const { return m_seen; }
    void TellOfBuildings(bool atTheWater) { m_seen.TellOfBuildings(atTheWater); }

private:
    struct Count
    {
        IDirect3DQuery9* query = nullptr;
        float samples = 0.0f;
        bool pending = false;
    };

    static constexpr int kCounts = 6;

    void Collect();

    Count m_counts[kCounts];
    WaterInView m_seen;
    int m_next = 0;
    int m_oldest = 0;
    bool m_open = false;
    bool m_unsupported = false;
};
