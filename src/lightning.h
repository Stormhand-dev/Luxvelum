#pragma once

#include <cstdint>
#include <vector>

constexpr uint32_t kThunderWeather = 86;
constexpr float kLeastRainWithLightning = 0.7f;
constexpr float kBoltDistance = 3000.0f;

enum class StormStrength
{
    None,
    HeavyRain,
    Thunder,
};

StormStrength StormIn(uint32_t weather, float rainIntensity);

struct BoltVertex
{
    float across;
    float up;
    float side;
    float along;
    float order;
    float channel;
};

struct BoltFlash
{
    float direction[2] = {};
    float strength = 0.0f;
    float revealed = 0.0f;
    float fade = 0.0f;
};

class LightningStorm
{
public:
    explicit LightningStorm(uint32_t seed = 0x2545F491u) : m_seed(seed) {}

    void Advance(double seconds, StormStrength storm);
    void Stop();

    const BoltFlash& Flash() const { return m_flash; }
    const std::vector<BoltVertex>& Vertices() const { return m_vertices; }
    unsigned Strikes() const { return m_strikes; }

private:
    struct Node
    {
        int parent;
        int children;
        float across;
        float up;
        bool channel;
    };

    enum class Phase
    {
        Waiting,
        Growing,
        Striking,
    };

    float Random(float low, float high);
    void BeginBolt();
    void GrowStep();
    void BeginStrike();
    void BuildVertices();
    void Strike(float step);

    uint32_t m_seed;
    double m_lastSeconds = -1.0;
    Phase m_phase = Phase::Waiting;
    float m_wait = -1.0f;
    float m_time = 0.0f;
    float m_rise = 0.0f;
    float m_hold = 0.0f;
    float m_fall = 0.0f;
    float m_firstStrength = 0.0f;
    float m_peakStrength = 0.0f;
    float m_scatter = 0.0f;
    float m_narrowing = 0.0f;
    float m_halfWidth = 0.0f;
    float m_direction[2] = {};
    bool m_grown = false;
    std::vector<Node> m_nodes;
    std::vector<BoltVertex> m_vertices;
    BoltFlash m_flash;
    unsigned m_strikes = 0;
};
