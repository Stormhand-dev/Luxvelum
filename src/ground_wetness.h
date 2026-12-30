#pragma once

class GroundWetness
{
public:
    float Advance(double seconds, float rainIntensity);
    void Dry() { m_wetness = 0.0f; }
    float Now() const { return m_wetness; }

private:
    double m_lastSeconds = -1.0;
    float m_wetness = 0.0f;
};
