#pragma once

struct WaterWindNow
{
    float speed = 0.0f;
    float direction[2] = {};
    double travelled[2] = {};
};

float WaterWindInRain(float rainIntensity);

class WaterWind
{
public:
    const WaterWindNow& Advance(double seconds, float speed, float rainIntensity, float changes);
    const WaterWindNow& Now() const { return m_now; }

private:
    WaterWindNow m_now;
    double m_lastSeconds = -1.0;
    double m_strayed[2] = {};
    float m_rainLog = 0.0f;
};
