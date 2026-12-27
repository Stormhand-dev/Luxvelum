#include "fog_layer_fold.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
constexpr double kHundredthsPerUnit = 0.01;
constexpr double kNearStartBias = 25.0;
constexpr double kMinimumFalloff = 1.0e-6;
constexpr double kMinimumHeightFactor = 1.0e-6;
constexpr double kMinimumDensityShare = 1.0e-3;
constexpr double kSingularFit = 1.0e-9;
constexpr double kMaxOpticalDepth = 20.0;
constexpr double kOpaqueSampleWeight = 1.0e-4;
constexpr double kOwnDensityPull = 0.01;
constexpr double kNegligibleOpticalDepth = 1.0e-9;
constexpr double kShareOffTheLevelRay = 0.02;
constexpr double kShareWithFullHeights = 0.05;
constexpr double kMostDensityOverTotal = 4.0;
constexpr int kFitDistances = 8;
constexpr double kFitDistanceYards[kFitDistances] = {50.0, 100.0, 200.0, 400.0, 700.0, 1000.0, 1500.0, 3000.0};

struct CurveLengths
{
    double even;
    double ramp;
};

struct Part
{
    const AuthoredLayer* layer;
    double weight;
    double density;
    double upperFactor;
    double lowerFactor;
    double upperAboveCamera;
    double lowerAboveCamera;
    double levelDensity;
    double opticalDepth[kFitDistances];
    double visibleShare;
};

CurveLengths LengthsOf(double start, double exponent, double distance)
{
    const double length = std::max(distance - start, 0.0);
    const double fraction = std::min(length / kFoldedCurveRange, 1.0);
    return {length, kFoldedCurveRange * std::pow(fraction, exponent + 1.0) / (exponent + 1.0)};
}

double ExponentOf(const AuthoredLayer& layer)
{
    return layer.exponent > 0.0f ? layer.exponent : 1.0;
}

double FalloffPerYard(double authored)
{
    return std::max(authored, 0.0) * kHundredthsPerUnit;
}

Part PartOf(const LayerShare& share, float cameraZ)
{
    const AuthoredLayer& layer = *share.layer;
    Part part = {};
    part.layer = &layer;
    part.weight = share.weight;
    part.density = static_cast<double>(share.weight) * layer.density;
    const double heightBase = (static_cast<double>(layer.relativeHeights) - 1.0) * cameraZ;
    part.upperAboveCamera = layer.upperHeight + heightBase;
    part.lowerAboveCamera = layer.lowerHeight + heightBase;
    part.upperFactor = std::exp(std::min(part.upperAboveCamera * FalloffPerYard(layer.upperDensity), 0.0));
    part.lowerFactor = std::exp(std::min(-part.lowerAboveCamera * FalloffPerYard(layer.lowerDensity), 0.0));
    part.levelDensity = part.density * part.upperFactor * part.lowerFactor;
    for (int i = 0; i < kFitDistances; ++i)
    {
        const CurveLengths lengths = LengthsOf(layer.start, ExponentOf(layer), kFitDistanceYards[i]);
        part.opticalDepth[i] =
            part.levelDensity * kHundredthsPerUnit * (lengths.even + layer.strength * lengths.ramp);
    }
    return part;
}

template <typename Weight, typename Value>
double Mean(const std::vector<Part>& parts, Weight weight, Value value)
{
    double sum = 0.0;
    double total = 0.0;
    for (const Part& part : parts)
    {
        sum += weight(part) * value(part);
        total += weight(part);
    }
    return total > 0.0 ? sum / total : 0.0;
}

template <typename Weight>
float MeanField(const std::vector<Part>& parts, Weight weight, float AuthoredLayer::*field)
{
    return static_cast<float>(Mean(parts, weight, [field](const Part& part) { return part.layer->*field; }));
}

template <typename Weight>
void MeanColour(const std::vector<Part>& parts, Weight weight, float (AuthoredLayer::*colour)[3], AuthoredLayer& out)
{
    for (int c = 0; c < 3; ++c)
        (out.*colour)[c] = static_cast<float>(
            Mean(parts, weight, [colour, c](const Part& part) { return (part.layer->*colour)[c]; }));
}

double HeightMatching(double meanFactor, double falloff)
{
    return falloff > kMinimumFalloff ? std::log(std::max(meanFactor, kMinimumHeightFactor)) / falloff : 0.0;
}

double TotalDensity(const std::vector<Part>& parts)
{
    double total = 0.0;
    for (const Part& part : parts)
        total += part.density;
    return total;
}

double FadedInByShare(double density, double total)
{
    const double share = std::min(density / total / kShareWithFullHeights, 1.0);
    return density * share * share * (3.0 - 2.0 * share);
}

void FoldHeights(const std::vector<Part>& parts, AuthoredLayer& out)
{
    const double total = TotalDensity(parts);
    const auto byDensity = [total](const Part& part) { return FadedInByShare(part.density, total); };
    out.upperDensity = MeanField(parts, byDensity, &AuthoredLayer::upperDensity);
    out.lowerDensity = MeanField(parts, byDensity, &AuthoredLayer::lowerDensity);
    const double upperFactor = Mean(parts, byDensity, [](const Part& part) { return part.upperFactor; });
    const double lowerFactor = Mean(parts, byDensity, [](const Part& part) { return part.lowerFactor; });
    const double clearAbove =
        Mean(parts, byDensity, [](const Part& part) { return std::max(part.upperAboveCamera, 0.0); });
    const double clearBelow =
        Mean(parts, byDensity, [](const Part& part) { return std::min(part.lowerAboveCamera, 0.0); });
    out.upperHeight =
        static_cast<float>(HeightMatching(upperFactor, FalloffPerYard(out.upperDensity)) + clearAbove);
    out.lowerHeight =
        static_cast<float>(clearBelow - HeightMatching(lowerFactor, FalloffPerYard(out.lowerDensity)));
}

double LevelHeightFactor(const AuthoredLayer& layer)
{
    return std::exp(std::min(layer.upperHeight * FalloffPerYard(layer.upperDensity), 0.0)) *
           std::exp(std::min(-layer.lowerHeight * FalloffPerYard(layer.lowerDensity), 0.0));
}

double DensityInView(const Part& part)
{
    return part.levelDensity + kShareOffTheLevelRay * part.density;
}

void FitDistanceCurve(const std::vector<Part>& parts, AuthoredLayer& out)
{
    const auto byNearness = [](const Part& part)
    {
        const double distance = part.layer->start + kNearStartBias;
        return DensityInView(part) / (distance * distance);
    };
    const auto byRamp = [](const Part& part) { return DensityInView(part) * part.layer->strength; };
    const double start = Mean(parts, byNearness, [](const Part& part) { return part.layer->start; });
    const double rampedExponent = Mean(parts, byRamp, [](const Part& part) { return ExponentOf(*part.layer); });
    const double exponent = rampedExponent > 0.0 ? rampedExponent : 1.0;
    double levelDensity = 0.0;
    for (const Part& part : parts)
        levelDensity += part.levelDensity;

    double evenEven = kOwnDensityPull, evenRamp = 0.0, rampRamp = 0.0;
    double evenTarget = kOwnDensityPull * levelDensity, rampTarget = 0.0;
    for (int i = 0; i < kFitDistances; ++i)
    {
        double target = 0.0;
        for (const Part& part : parts)
            target += part.opticalDepth[i];
        const double visibility = std::exp(-2.0 * std::min(target, kMaxOpticalDepth)) + kOpaqueSampleWeight;
        const CurveLengths lengths = LengthsOf(start, exponent, kFitDistanceYards[i]);
        const double even = lengths.even * kHundredthsPerUnit;
        const double ramp = lengths.ramp * kHundredthsPerUnit;
        evenEven += visibility * even * even;
        evenRamp += visibility * even * ramp;
        rampRamp += visibility * ramp * ramp;
        evenTarget += visibility * even * target;
        rampTarget += visibility * ramp * target;
    }
    double evenDensity = evenTarget / evenEven;
    double rampDensity = 0.0;
    const double determinant = evenEven * rampRamp - evenRamp * evenRamp;
    if (determinant > kSingularFit * evenEven * rampRamp)
    {
        evenDensity = (evenTarget * rampRamp - rampTarget * evenRamp) / determinant;
        rampDensity = (evenEven * rampTarget - evenRamp * evenTarget) / determinant;
        const double leastDensity = kMinimumDensityShare * levelDensity;
        if (evenDensity < leastDensity)
        {
            evenDensity = leastDensity;
            rampDensity = std::max((rampTarget - evenRamp * evenDensity) / rampRamp, 0.0);
        }
        else if (rampDensity < 0.0)
        {
            rampDensity = 0.0;
            evenDensity = evenTarget / evenEven;
        }
    }
    out.start = static_cast<float>(start);
    out.exponent = static_cast<float>(exponent);
    out.density = static_cast<float>(std::min(evenDensity / std::max(LevelHeightFactor(out), kMinimumHeightFactor),
                                              kMostDensityOverTotal * TotalDensity(parts)));
    out.strength = static_cast<float>(evenDensity > 0.0 ? rampDensity / evenDensity : 0.0);
}

void MeasureVisibleShares(std::vector<Part>& parts)
{
    const double totalDensity = TotalDensity(parts);
    for (Part& part : parts)
        part.visibleShare = kShareOffTheLevelRay * part.density / totalDensity;
    for (int i = 0; i < kFitDistances; ++i)
    {
        double total = 0.0;
        for (const Part& part : parts)
            total += part.opticalDepth[i];
        if (total < kNegligibleOpticalDepth)
            continue;
        const double opacity = 1.0 - std::exp(-std::min(total, kMaxOpticalDepth));
        for (Part& part : parts)
            part.visibleShare += part.opticalDepth[i] / total * opacity;
    }
}

void FoldLight(const std::vector<Part>& parts, AuthoredLayer& out)
{
    const auto byVisible = [](const Part& part) { return part.visibleShare; };
    const auto bySunlight = [](const Part& part) { return part.visibleShare * part.layer->intensity; };
    MeanColour(parts, byVisible, &AuthoredLayer::emissive, out);
    MeanColour(parts, byVisible, &AuthoredLayer::shadowEmissive, out);
    MeanColour(parts, bySunlight, &AuthoredLayer::diffuse, out);
    out.intensity = MeanField(parts, byVisible, &AuthoredLayer::intensity);
    out.g = MeanField(parts, bySunlight, &AuthoredLayer::g);
    out.sunless = MeanField(parts, bySunlight, &AuthoredLayer::sunless);
    out.sunlessByDay = MeanField(parts, bySunlight, &AuthoredLayer::sunlessByDay);
    out.clearSky = MeanField(parts, byVisible, &AuthoredLayer::clearSky);
    out.shadowed = MeanField(parts, byVisible, &AuthoredLayer::shadowed);
    out.shadowMultiplier = MeanField(parts, byVisible, &AuthoredLayer::shadowMultiplier);
}

void FoldNoise(const std::vector<Part>& parts, AuthoredLayer& out)
{
    double visible = 0.0;
    for (const Part& part : parts)
        visible += part.visibleShare;
    double strongest = 0.0;
    for (const Part& part : parts)
    {
        const double strength = NoiseStrengthAtWeight(static_cast<float>(part.weight)) *
                                part.layer->noise.presence * part.visibleShare / visible;
        if (strength <= strongest)
            continue;
        strongest = strength;
        out.noise = part.layer->noise;
        out.noise.presence = static_cast<float>(strength);
    }
}

AuthoredLayer OwnLayer(const Part& part)
{
    AuthoredLayer out = *part.layer;
    out.density = static_cast<float>(part.density);
    out.upperHeight = static_cast<float>(part.upperAboveCamera);
    out.lowerHeight = static_cast<float>(part.lowerAboveCamera);
    out.noise.presence *= NoiseStrengthAtWeight(static_cast<float>(part.weight));
    return out;
}
}

float NoiseStrengthAtWeight(float weight)
{
    return std::clamp((weight - kNoiseWeightGate) / (1.0f - kNoiseWeightGate), 0.0f, 1.0f);
}

AuthoredLayer FoldLayers(const LayerShare* shares, int count, float cameraZ)
{
    std::vector<Part> parts;
    parts.reserve(count);
    for (int i = 0; i < count; ++i)
        if (shares[i].layer->density > 0.0f && shares[i].weight > 0.0f)
            parts.push_back(PartOf(shares[i], cameraZ));
    AuthoredLayer out = {};
    if (parts.empty())
        return out;
    if (parts.size() == 1)
        out = OwnLayer(parts[0]);
    else
    {
        MeasureVisibleShares(parts);
        FoldHeights(parts, out);
        FitDistanceCurve(parts, out);
        FoldLight(parts, out);
        FoldNoise(parts, out);
        out.flags = std::max_element(parts.begin(), parts.end(), [](const Part& a, const Part& b) {
                        return a.density < b.density;
                    })->layer->flags;
    }
    out.relativeHeights = 1.0f;
    return out;
}

float LevelRayOpticalDepth(const AuthoredLayer& layer, float distance)
{
    const CurveLengths lengths = LengthsOf(layer.start, ExponentOf(layer), distance);
    return static_cast<float>(layer.density * kHundredthsPerUnit * LevelHeightFactor(layer) *
                              (lengths.even + layer.strength * lengths.ramp));
}
