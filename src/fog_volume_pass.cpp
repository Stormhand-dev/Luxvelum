#include "fog_volume_pass.h"

#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
constexpr double kBakeBudgetSeconds = 0.00025;
constexpr D3DFORMAT kGridFormat = D3DFMT_A16B16G16R16F;

bool FiltersGridFormat(IDirect3DDevice9* dev)
{
    IDirect3D9* d3d = nullptr;
    D3DDEVICE_CREATION_PARAMETERS created = {};
    D3DDISPLAYMODE mode = {};
    if (FAILED(dev->GetDirect3D(&d3d)) || !d3d)
        return false;
    const bool filters = SUCCEEDED(dev->GetCreationParameters(&created)) &&
                         SUCCEEDED(d3d->GetAdapterDisplayMode(created.AdapterOrdinal, &mode)) &&
                         SUCCEEDED(d3d->CheckDeviceFormat(created.AdapterOrdinal, created.DeviceType, mode.Format,
                                                          D3DUSAGE_QUERY_FILTER, D3DRTYPE_VOLUMETEXTURE,
                                                          kGridFormat));
    d3d->Release();
    return filters;
}
}

FogVolumeScene FogVolumeSceneFor(const FrameInputs& in, const FogParams& fog)
{
    FogVolumeScene scene = {};
    scene.mapId = in.mapId;
    std::memcpy(scene.camera, in.camPos, sizeof(scene.camera));
    std::memcpy(scene.fogColour, fog.clientFogColour, sizeof(scene.fogColour));
    scene.linear = fog.linear;
    return scene;
}

FogVolumeRegisters FogVolumeRegistersFor(const FogVolumeGrid& grid, const FogVolumeNoiseScroll& scroll,
                                         const FogParams& fog, const float* camera, bool noiseBound)
{
    FogVolumeRegisters registers = {};
    for (int i = 0; i < kFogGridCount; ++i)
    {
        std::memcpy(registers.grids[i], grid.places[i].origin, sizeof(grid.places[i].origin));
        registers.grids[i][3] = 1.0f / (grid.places[i].cellYards * kFogGridSide);
    }
    for (int octave = 0; octave < kFogVolumeNoiseOctaves; ++octave)
        scroll.OctaveRegister(octave, registers.noise[octave]);
    const FogVolumeNoise& noise = scroll.Noise();
    const float curve[4] = {noise.pivot, noise.pivot * noise.shape, (1.0f - noise.pivot) * noise.shape,
                            noise.shape + 1.0f};
    std::memcpy(registers.curve, curve, sizeof(curve));
    registers.share[0] = 1.0f / noise.mean;
    registers.share[1] = noiseBound ? noise.share : 0.0f;
    const FogVolumeRange range = RangeSeenFrom(grid, camera);
    const float reach[4] = {range.nearest, range.farthest, fog.volumeDensity, fog.volumeLight};
    std::memcpy(registers.reach, reach, sizeof(reach));
    return registers;
}

FogVolumePass::~FogVolumePass()
{
    Release();
}

void FogVolumePass::Release()
{
    if (m_texture)
        m_texture->Release();
    m_texture = nullptr;
    m_uploadedRevision = 0;
    m_textureFailed = false;
    m_drawn = false;
}

void FogVolumePass::Advance(const FrameInputs& in, const FogParams& fog, double seconds)
{
    const std::vector<FogVolume>& volumes = GlobalFogVolumes().Volumes();
    m_drawn = false;
    if (volumes.empty() || !(fog.volumeDensity > 0.0f) || m_textureFailed)
        return;
    const FogVolumeScene scene = FogVolumeSceneFor(in, fog);
    m_baker.Advance(volumes, scene, kBakeBudgetSeconds);
    m_drawn = m_baker.Grid() != nullptr;
    if (m_drawn)
        m_scroll.Advance(volumes, scene, seconds);
}

bool FogVolumePass::EnsureTexture(IDirect3DDevice9* dev)
{
    if (m_texture || m_textureFailed)
        return m_texture != nullptr;
    if (!FiltersGridFormat(dev) ||
        FAILED(dev->CreateVolumeTexture(kFogGridSide, kFogGridSide, kFogGridSlices, 1, 0, kGridFormat,
                                        D3DPOOL_MANAGED, &m_texture, nullptr)))
    {
        m_texture = nullptr;
        m_textureFailed = true;
        VF_LOG_ERROR("fog volumes: no filtered fp16 volume texture on this device; places keep no fog of their own");
    }
    m_uploadedRevision = 0;
    return m_texture != nullptr;
}

bool FogVolumePass::FillTexture(const FogVolumeGrid& grid)
{
    D3DLOCKED_BOX locked = {};
    if (FAILED(m_texture->LockBox(0, &locked, nullptr, 0)))
        return false;
    constexpr size_t kRowValues = static_cast<size_t>(kFogGridSide) * kFogGridChannels;
    const uint16_t* row = grid.texels.data();
    for (int z = 0; z < kFogGridSlices; ++z)
        for (int y = 0; y < kFogGridSide; ++y, row += kRowValues)
            std::memcpy(static_cast<BYTE*>(locked.pBits) + z * locked.SlicePitch + y * locked.RowPitch, row,
                        kRowValues * sizeof(uint16_t));
    return SUCCEEDED(m_texture->UnlockBox(0));
}

bool FogVolumePass::Upload(IDirect3DDevice9* dev, const FrameInputs& in, const FogParams& fog, bool noiseBound)
{
    const FogVolumeGrid* grid = m_drawn ? m_baker.Grid() : nullptr;
    FogVolumeRegisters registers = {};
    m_drawn = grid && EnsureTexture(dev) &&
              (m_uploadedRevision == m_baker.Revision() || FillTexture(*grid));
    if (m_drawn)
    {
        m_uploadedRevision = m_baker.Revision();
        registers = FogVolumeRegistersFor(*grid, m_scroll, fog, in.camPos, noiseBound);
    }
    m_farthestYards = registers.reach[1];
    dev->SetPixelShaderConstantF(kFogVolumeRegister, &registers.grids[0][0],
                                 sizeof(registers) / sizeof(float[4]));
    return m_drawn;
}

void FogVolumePass::LogSummary(const FrameInputs& in, const FogParams& fog) const
{
    const FogVolumeGrid* grid = m_drawn ? m_baker.Grid() : nullptr;
    if (!grid)
        return;
    const FogVolumeNoise& noise = m_scroll.Noise();
    VF_LOG_INFO("  fog volumes: %d in reach, volume %d nearest at %.0f yd; density %.2f light %.2f, noise share %.2f "
                "pivot %.2f tiles %.0f/%.0f yd",
                grid->volumeCount, grid->nearestVolumeId, RangeSeenFrom(*grid, in.camPos).nearest, fog.volumeDensity,
                fog.volumeLight, noise.share, noise.pivot, noise.tileYards[0], noise.tileYards[1]);
}
