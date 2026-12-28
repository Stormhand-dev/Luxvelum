#pragma once

namespace march_registers
{
constexpr UINT kRegisters = 99;
constexpr UINT kCelestialLight = 9;
constexpr UINT kMarch = 11;
constexpr UINT kFirstLayer = 12;
constexpr UINT kLocalLights = 53;
constexpr UINT kFogVolumeReach = 60;

HRESULT Upload(IDirect3DDevice9* device, const float (*constants)[4])
{
    float uploaded[kRegisters][4];
    std::memcpy(uploaded, constants, sizeof(uploaded));
    const float* variation = constants[kDensityVariationRegister];
    DensityVariationRegister(variation[0], variation[1], variation[2], variation[3],
                             uploaded[kDensityVariationRegister]);
    FogLayer layers[kFogLayers];
    std::memcpy(layers, constants[kFirstLayer], sizeof(layers));
    const float* lights = constants[kLocalLights];
    const MarchConstants march =
        MarchConstantsFor(layers, constants[kCelestialLight][3], constants[kMarch][1],
                          constants[kFogVolumeReach][1], {lights[1], lights[2], lights[3]});
    std::memcpy(uploaded[kMarchConstantRegister], &march, sizeof(march));
    return device->SetPixelShaderConstantF(0, &uploaded[0][0], kRegisters);
}
}
