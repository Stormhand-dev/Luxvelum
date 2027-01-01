#include "weather_renderer.h"

#include "cloud_cover.h"
#include "fullscreen_triangle.h"
#include "log.h"
#include "water_renderer.h"
#include "world_constants.h"
#include "world_shadows.h"

#include "ps_bolt.h"
#include "ps_flash.h"
#include "ps_land_shade.h"
#include "ps_splash.h"
#include "ps_wet_ground.h"
#include "ps_wet_surroundings.h"
#include "vs_bolt.h"
#include "vs_fullscreen.h"
#include "vs_splash.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>

namespace
{
constexpr float kFarthestWeather = 2000.0f;
constexpr double kSecondsBetweenShelterUploads = 0.1;
constexpr int kDropsPerStep = 44;
constexpr int kSplashDrops = kDropsPerStep * static_cast<int>(kMostPuddleSteps);
constexpr int kCornersPerDrop = 6;
constexpr DWORD kColourChannels = D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE;
constexpr DWORD kEverySample = 0xFFFFFFFF;
constexpr DWORD kRenderTargets = 4;
constexpr UINT kStreams = 4;
constexpr float kDropBrightness = 0.6f;
constexpr float kDropOpacity = 0.6f;
constexpr float kNarrowestInPixels = 1.5f;
constexpr float kFlashColour[3] = {0x7B / 255.0f, 0x58 / 255.0f, 1.0f};
constexpr float kWhitenedFlash = 0.55f;
constexpr float kFlashMultiplies = 0.95f;
constexpr float kFlashAdds = 0.07f;
constexpr float kBoltBrightness = 1.6f;
constexpr float kBoltHeightInFlash = 0.8f;
constexpr float kBehindEverything = 0.9998f;
constexpr float kMoonGlint = 0.35f;
constexpr UINT kSurroundingsWidth = 2048;
constexpr DWORD kEveryChannel = kColourChannels | D3DCOLORWRITEENABLE_ALPHA;
constexpr float kLeastHeightOverGround = 0.5f;
constexpr int kSkyTop = 0;
constexpr int kSkyMiddle = 1;

template <typename T>
void SafeRelease(T*& p)
{
    if (p)
    {
        p->Release();
        p = nullptr;
    }
}

struct DropCorner
{
    float seed[4];
    float corner[2];
};

struct Colour
{
    float r;
    float g;
    float b;
};

Colour FromArgb(uint32_t colour)
{
    return {((colour >> 16) & 0xFF) / 255.0f, ((colour >> 8) & 0xFF) / 255.0f, (colour & 0xFF) / 255.0f};
}

float WrappedCell(float coordinate)
{
    const double cells = kShelterCells;
    return static_cast<float>(coordinate - std::floor(coordinate / cells) * cells);
}

void ShelterPlace(const FrameInputs& in, float (&out)[4])
{
    out[0] = WrappedCell(in.camPos[0]);
    out[1] = WrappedCell(in.camPos[1]);
    out[2] = in.camPos[2];
    out[3] = kShelterReach;
}

RECT ViewportRect(const D3DVIEWPORT9& vp)
{
    return {static_cast<LONG>(vp.X), static_cast<LONG>(vp.Y), static_cast<LONG>(vp.X + vp.Width),
            static_cast<LONG>(vp.Y + vp.Height)};
}

void SampleFrom(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* texture, D3DTEXTUREADDRESS address,
                D3DTEXTUREFILTERTYPE filter)
{
    dev->SetTexture(stage, texture);
    dev->SetSamplerState(stage, D3DSAMP_ADDRESSU, address);
    dev->SetSamplerState(stage, D3DSAMP_ADDRESSV, address);
    dev->SetSamplerState(stage, D3DSAMP_MAGFILTER, filter);
    dev->SetSamplerState(stage, D3DSAMP_MINFILTER, filter);
    dev->SetSamplerState(stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, FALSE);
    dev->SetSamplerState(stage, D3DSAMP_MAXMIPLEVEL, 0);
}

void SetDrawState(IDirect3DDevice9* dev, const D3DVIEWPORT9& viewport, bool depthTested)
{
    dev->SetRenderState(D3DRS_ZENABLE, depthTested ? D3DZB_TRUE : D3DZB_FALSE);
    dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    dev->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, kColourChannels);
    dev->SetRenderState(D3DRS_MULTISAMPLEMASK, kEverySample);
    dev->SetRenderState(D3DRS_DEPTHBIAS, 0);
    dev->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
    const RECT scissor = ViewportRect(viewport);
    dev->SetViewport(&viewport);
    dev->SetScissorRect(&scissor);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
}

void Blend(IDirect3DDevice9* dev, D3DBLEND source, D3DBLEND destination)
{
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    dev->SetRenderState(D3DRS_SRCBLEND, source);
    dev->SetRenderState(D3DRS_DESTBLEND, destination);
}

void StepsAround(const FrameInputs& in, const PuddleSteps& steps, double now, float (&place)[kMostPuddleSteps][4],
                 float (&way)[kMostPuddleSteps][4])
{
    for (size_t i = 0; i < kMostPuddleSteps; ++i)
    {
        const PuddleStep& step = steps.Steps()[i];
        const double age = now - step.seconds;
        const bool live = age >= 0.0 && age < kPuddleStepSeconds;
        for (int axis = 0; axis < 3; ++axis)
            place[i][axis] = live ? step.position[axis] - in.camPos[axis] : 0.0f;
        place[i][3] = live ? static_cast<float>(age) : 0.0f;
        way[i][0] = step.direction[0];
        way[i][1] = step.direction[1];
        way[i][2] = live ? step.strength : 0.0f;
        way[i][3] = step.turn;
    }
}

void RingsAround(const FrameInputs& in, const WetGroundLook& look, float (&rings)[kMostPuddleSteps][4])
{
    if (!look.steps)
        return;
    float place[kMostPuddleSteps][4];
    float way[kMostPuddleSteps][4];
    StepsAround(in, *look.steps, look.now, place, way);
    for (size_t i = 0; i < kMostPuddleSteps; ++i)
    {
        rings[i][0] = place[i][0];
        rings[i][1] = place[i][1];
        rings[i][2] = place[i][3];
        rings[i][3] = way[i][2];
    }
}
}

class WeatherRenderer::ClientState
{
public:
    ClientState(IDirect3DDevice9* dev, IDirect3DStateBlock9*& block) : m_dev(dev)
    {
        if (!block && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &block)))
            block = nullptr;
        if (!block || FAILED(block->Capture()))
            return;
        m_block = block;
        for (DWORD i = 0; i < kRenderTargets; ++i)
            if (FAILED(dev->GetRenderTarget(i, &m_targets[i])))
                m_targets[i] = nullptr;
        if (FAILED(dev->GetDepthStencilSurface(&m_depth)))
            m_depth = nullptr;
        if (FAILED(dev->GetTexture(D3DVERTEXTEXTURESAMPLER0, &m_vertexTexture)))
            m_vertexTexture = nullptr;
        for (UINT i = 0; i < kStreams; ++i)
            if (FAILED(dev->GetStreamSource(i, &m_streams[i].buffer, &m_streams[i].offset, &m_streams[i].stride)))
                m_streams[i] = {};
    }

    ~ClientState()
    {
        if (m_block)
        {
            for (DWORD i = 0; i < kRenderTargets; ++i)
                if (i > 0 || m_targets[i])
                    m_dev->SetRenderTarget(i, m_targets[i]);
            m_dev->SetDepthStencilSurface(m_depth);
            m_block->Apply();
            m_dev->SetTexture(D3DVERTEXTEXTURESAMPLER0, m_vertexTexture);
            for (UINT i = 0; i < kStreams; ++i)
                m_dev->SetStreamSource(i, m_streams[i].buffer, m_streams[i].offset, m_streams[i].stride);
        }
        for (IDirect3DSurface9*& target : m_targets)
            SafeRelease(target);
        SafeRelease(m_depth);
        SafeRelease(m_vertexTexture);
        for (Stream& stream : m_streams)
            SafeRelease(stream.buffer);
    }

    ClientState(const ClientState&) = delete;
    ClientState& operator=(const ClientState&) = delete;

    bool Held() const { return m_block && m_targets[0]; }
    IDirect3DSurface9* Target() const { return m_targets[0]; }

    void KeepOnlyTheFirstTarget()
    {
        for (DWORD i = 1; i < kRenderTargets; ++i)
            if (m_targets[i])
                m_dev->SetRenderTarget(i, nullptr);
    }

private:
    struct Stream
    {
        IDirect3DVertexBuffer9* buffer = nullptr;
        UINT offset = 0;
        UINT stride = 0;
    };

    IDirect3DDevice9* m_dev;
    IDirect3DStateBlock9* m_block = nullptr;
    IDirect3DSurface9* m_targets[kRenderTargets] = {};
    IDirect3DSurface9* m_depth = nullptr;
    IDirect3DBaseTexture9* m_vertexTexture = nullptr;
    Stream m_streams[kStreams];
};

WeatherRenderer::~WeatherRenderer()
{
    ReleaseAll();
}

void WeatherRenderer::ReleaseDefaultPool()
{
    SafeRelease(m_sceneCopy);
    m_sceneCopyDesc = {};
    SafeRelease(m_state);
    m_wetGroundTimer.Release();
    m_surroundingsTimer.Release();
    m_landShadeTimer.Release();
    m_surroundings.Release();
}

void WeatherRenderer::ReleaseAll()
{
    ReleaseDefaultPool();
    SafeRelease(m_fullscreen);
    SafeRelease(m_splashVertices);
    SafeRelease(m_boltVertices);
    SafeRelease(m_wetGround);
    SafeRelease(m_surroundingsShader);
    SafeRelease(m_landShade);
    SafeRelease(m_hills);
    SafeRelease(m_clouds);
    m_hillsSerial = 0;
    SafeRelease(m_splash);
    SafeRelease(m_bolt);
    SafeRelease(m_flash);
    SafeRelease(m_fullscreenLayout);
    SafeRelease(m_dropLayout);
    SafeRelease(m_boltLayout);
    SafeRelease(m_drops);
    SafeRelease(m_shelter);
    m_shelterUploaded = -1.0;
    m_unsupportedDevice = nullptr;
}

bool WeatherRenderer::Skip(const char* reason)
{
    m_skip = reason;
    return false;
}

bool WeatherRenderer::EnsureShaders(IDirect3DDevice9* dev)
{
    if (m_unsupportedDevice == dev)
        return Skip("weather shaders unsupported");
    if (m_boltLayout)
        return true;
    static const D3DVERTEXELEMENT9 kFullscreen[] = {
        {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        D3DDECL_END(),
    };
    static const D3DVERTEXELEMENT9 kDrop[] = {
        {0, offsetof(DropCorner, seed), D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, offsetof(DropCorner, corner), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END(),
    };
    static const D3DVERTEXELEMENT9 kBolt[] = {
        {0, offsetof(BoltVertex, across), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, offsetof(BoltVertex, side), D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END(),
    };
    const auto code = [](const BYTE* bytes) { return reinterpret_cast<const DWORD*>(bytes); };
    const HRESULT results[] = {
        dev->CreateVertexShader(code(g_vs_fullscreen), &m_fullscreen),
        dev->CreateVertexShader(code(g_vs_splash), &m_splashVertices),
        dev->CreateVertexShader(code(g_vs_bolt), &m_boltVertices),
        dev->CreatePixelShader(code(g_ps_wet_ground), &m_wetGround),
        dev->CreatePixelShader(code(g_ps_wet_surroundings), &m_surroundingsShader),
        dev->CreatePixelShader(code(g_ps_land_shade), &m_landShade),
        dev->CreatePixelShader(code(g_ps_splash), &m_splash),
        dev->CreatePixelShader(code(g_ps_bolt), &m_bolt),
        dev->CreatePixelShader(code(g_ps_flash), &m_flash),
        dev->CreateVertexDeclaration(kFullscreen, &m_fullscreenLayout),
        dev->CreateVertexDeclaration(kDrop, &m_dropLayout),
        dev->CreateVertexDeclaration(kBolt, &m_boltLayout),
    };
    if (std::all_of(std::begin(results), std::end(results), [](HRESULT result) { return SUCCEEDED(result); }))
        return true;
    ReleaseAll();
    m_unsupportedDevice = dev;
    VF_LOG_ERROR("weather shaders could not be created; wet ground and lightning stay the client's");
    return Skip("weather shaders unsupported");
}

bool WeatherRenderer::EnsureDrops(IDirect3DDevice9* dev)
{
    if (m_drops)
        return true;
    static const float kCorners[kCornersPerDrop][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    std::mt19937 random(12340u);
    std::uniform_real_distribution<float> share(0.0f, 1.0f);
    std::vector<DropCorner> corners;
    corners.reserve(static_cast<size_t>(kSplashDrops) * kCornersPerDrop);
    for (int drop = 0; drop < kSplashDrops; ++drop)
    {
        DropCorner corner = {{share(random), share(random), share(random), static_cast<float>(drop / kDropsPerStep)},
                             {}};
        for (const float (&place)[2] : kCorners)
        {
            std::copy_n(place, 2, corner.corner);
            corners.push_back(corner);
        }
    }
    const UINT bytes = static_cast<UINT>(corners.size() * sizeof(DropCorner));
    if (FAILED(dev->CreateVertexBuffer(bytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &m_drops, nullptr)))
        m_drops = nullptr;
    void* memory = nullptr;
    if (!m_drops || FAILED(m_drops->Lock(0, bytes, &memory, 0)))
    {
        SafeRelease(m_drops);
        return Skip("no vertex buffer for the drops");
    }
    std::memcpy(memory, corners.data(), bytes);
    m_drops->Unlock();
    return true;
}

bool WeatherRenderer::UploadShelter(IDirect3DDevice9* dev, RainShelter& shelter)
{
    if (!m_shelter && FAILED(dev->CreateTexture(kShelterCells, kShelterCells, 1, 0, D3DFMT_A32B32G32R32F,
                                                D3DPOOL_MANAGED, &m_shelter, nullptr)))
    {
        m_shelter = nullptr;
        return Skip("no texture for the roofs");
    }
    const double now = WaterClockSeconds();
    const bool uploaded = m_shelterUploaded >= 0.0;
    if (uploaded && (m_shelterSerial == shelter.Serial() || now - m_shelterUploaded < kSecondsBetweenShelterUploads))
        return true;
    D3DLOCKED_RECT locked = {};
    if (FAILED(m_shelter->LockRect(0, &locked, nullptr, 0)))
        return Skip("the roofs could not be uploaded");
    m_shelterSerial = shelter.Serial();
    shelter.FillTexels(static_cast<float*>(locked.pBits), locked.Pitch / static_cast<int>(sizeof(float)));
    m_shelter->UnlockRect(0);
    m_shelterUploaded = now;
    return true;
}

void WeatherRenderer::BindShelter(IDirect3DDevice9* dev, DWORD stage) const
{
    SampleFrom(dev, stage, m_shelter, D3DTADDRESS_WRAP, D3DTEXF_POINT);
}

bool WeatherRenderer::EnsureSceneCopy(IDirect3DDevice9* dev, const D3DSURFACE_DESC& target)
{
    if (m_sceneCopy && m_sceneCopyDesc.Width == target.Width && m_sceneCopyDesc.Height == target.Height &&
        m_sceneCopyDesc.Format == target.Format)
        return true;
    SafeRelease(m_sceneCopy);
    if (FAILED(dev->CreateTexture(target.Width, target.Height, 1, D3DUSAGE_RENDERTARGET, target.Format,
                                  D3DPOOL_DEFAULT, &m_sceneCopy, nullptr)))
    {
        m_sceneCopy = nullptr;
        return false;
    }
    m_sceneCopyDesc = target;
    return true;
}

bool WeatherRenderer::UploadHills(IDirect3DDevice9* dev, const FarShadow& hills)
{
    if (!m_hills && FAILED(dev->CreateTexture(kFarShadowVertices, kFarShadowVertices, 1, 0, D3DFMT_G32R32F,
                                              D3DPOOL_MANAGED, &m_hills, nullptr)))
    {
        m_hills = nullptr;
        return false;
    }
    if (m_hillsSerial == hills.Serial())
        return true;
    D3DLOCKED_RECT locked = {};
    if (FAILED(m_hills->LockRect(0, &locked, nullptr, 0)))
        return false;
    for (int row = 0; row < kFarShadowVertices; ++row)
        std::memcpy(static_cast<unsigned char*>(locked.pBits) + row * locked.Pitch,
                    hills.Vertices() + row * kFarShadowVertices, kFarShadowVertices * sizeof(FarShadowVertex));
    m_hills->UnlockRect(0);
    m_hillsSerial = hills.Serial();
    return true;
}

bool WeatherRenderer::EnsureClouds(IDirect3DDevice9* dev)
{
    if (m_clouds)
        return true;
    if (FAILED(dev->CreateTexture(kCloudCoverTexels, kCloudCoverTexels, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                  &m_clouds, nullptr)))
        m_clouds = nullptr;
    D3DLOCKED_RECT locked = {};
    if (!m_clouds || FAILED(m_clouds->LockRect(0, &locked, nullptr, 0)))
    {
        SafeRelease(m_clouds);
        return false;
    }
    const std::vector<uint32_t> cover = MakeCloudCover();
    for (int row = 0; row < kCloudCoverTexels; ++row)
        std::memcpy(static_cast<unsigned char*>(locked.pBits) + row * locked.Pitch,
                    cover.data() + row * kCloudCoverTexels, kCloudCoverTexels * sizeof(uint32_t));
    m_clouds->UnlockRect(0);
    return true;
}

bool WeatherRenderer::DrawLandShade(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                                    const LandShadeLook& look)
{
    D3DSURFACE_DESC depthDesc = {};
    float common[9][4];
    if (!depth.texture || FAILED(depth.texture->GetLevelDesc(0, &depthDesc)) || !EnsureShaders(dev) ||
        !BuildWorldConstants(in, depthDesc, kFarthestWeather, common))
        return Skip("no depth for the land's shade");
    const float hills = look.hills && UploadHills(dev, *look.hills) ? look.hillShade : 0.0f;
    const float clouds = EnsureClouds(dev) ? look.cloudShade : 0.0f;
    if (!(hills > 0.0f) && !(clouds > 0.0f))
        return Skip("nothing shades the land");
    ClientState client(dev, m_state);
    if (!client.Held())
        return Skip("the client's state could not be kept");
    const bool timed = m_landShadeTimer.Prepare(dev);
    if (timed)
        m_landShadeTimer.Begin(dev);
    const bool depthReady = depth.Refresh(dev);
    if (depthReady)
    {
        client.KeepOnlyTheFirstTarget();
        dev->SetDepthStencilSurface(nullptr);
        SetDrawState(dev, in.viewport, false);
        Blend(dev, D3DBLEND_DESTCOLOR, D3DBLEND_ZERO);
        dev->SetVertexShader(m_fullscreen);
        dev->SetVertexDeclaration(m_fullscreenLayout);
        dev->SetPixelShader(m_landShade);
        dev->SetPixelShaderConstantF(0, &common[0][0], 9);
        float place[2] = {};
        if (look.hills)
            look.hills->PlaceOf(in.camPos, place);
        const Colour ambient = FromArgb(in.ambientColor);
        const Colour direct = FromArgb(in.directColor);
        const CloudDrift drift = DriftOfTheClouds(in.camPos, look.toLight, look.seconds);
        const float rows[6][4] = {
            {place[0], place[1], hills, 0.0f},
            {look.toLight[0], look.toLight[1], look.toLight[2], 0.0f},
            {ambient.r, ambient.g, ambient.b, in.camPos[2]},
            {direct.r, direct.g, direct.b, clouds},
            {drift.place[0][0], drift.place[0][1], drift.place[1][0], drift.place[1][1]},
            {drift.perYard[0], drift.perYard[1], 0.0f, 0.0f},
        };
        dev->SetPixelShaderConstantF(9, &rows[0][0], 6);
        UploadWorldShadows(dev, in.camPos, 1.0f);
        SampleFrom(dev, 0, depth.texture, D3DTADDRESS_CLAMP, D3DTEXF_POINT);
        SampleFrom(dev, 1, m_hills, D3DTADDRESS_CLAMP, D3DTEXF_POINT);
        SampleFrom(dev, 2, m_clouds, D3DTADDRESS_WRAP, D3DTEXF_LINEAR);
        DrawFullscreenTriangle(dev);
    }
    if (timed)
        m_landShadeTimer.End();
    return depthReady || Skip("the depth could not be copied");
}

bool WeatherRenderer::DrawWetGround(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                                    const WaterInputs& sky, const WetGroundLook& look)
{
    if (!(look.wetness > 0.0f) || !m_shelter)
        return Skip("the ground is dry");
    D3DSURFACE_DESC depthDesc = {};
    float common[9][4];
    if (!depth.texture || FAILED(depth.texture->GetLevelDesc(0, &depthDesc)) || !EnsureShaders(dev) ||
        !BuildWorldConstants(in, depthDesc, kFarthestWeather, common))
        return Skip("no depth for the wet ground");
    ClientState client(dev, m_state);
    if (!client.Held())
        return Skip("the client's state could not be kept");
    const bool timed = m_wetGroundTimer.Prepare(dev);
    if (timed)
        m_wetGroundTimer.Begin(dev);
    D3DSURFACE_DESC target = {};
    client.Target()->GetDesc(&target);
    IDirect3DSurface9* copy = nullptr;
    const bool copied = look.reflections && look.puddles > 0.0f && EnsureSceneCopy(dev, target) &&
                        SUCCEEDED(m_sceneCopy->GetSurfaceLevel(0, &copy)) &&
                        SUCCEEDED(dev->StretchRect(client.Target(), nullptr, copy, nullptr, D3DTEXF_NONE));
    SafeRelease(copy);
    const bool depthReady = depth.Refresh(dev);
    if (depthReady)
    {
        client.KeepOnlyTheFirstTarget();
        dev->SetDepthStencilSurface(nullptr);
        SetDrawState(dev, in.viewport, false);
        Blend(dev, D3DBLEND_ONE, D3DBLEND_SRCALPHA);
        dev->SetVertexShader(m_fullscreen);
        dev->SetVertexDeclaration(m_fullscreenLayout);
        dev->SetPixelShader(m_wetGround);
        dev->SetPixelShaderConstantF(0, &common[0][0], 9);
        const Colour top = FromArgb(sky.skyColors[kSkyTop]);
        const Colour middle = FromArgb(sky.skyColors[kSkyMiddle]);
        const Colour horizon = FromArgb(in.fogColor);
        const Colour light = FromArgb(in.directColor);
        const float glint = in.lightIsMoon ? kMoonGlint : 1.0f;
        IDirect3DTexture9* const remembered = m_surroundings.MapFor(in.mapId, in.camPos, look.now);
        float rows[11][4] = {
            {},
            {look.wetness, look.puddles, copied ? 1.0f : 0.0f, look.seconds},
            {top.r, top.g, top.b, look.ripples},
            {middle.r, middle.g, middle.b, remembered ? 1.0f : 0.0f},
            {horizon.r, horizon.g, horizon.b, look.mirror},
            {in.toLight[0], in.toLight[1], in.toLight[2], glint},
            {light.r, light.g, light.b, 0.0f},
        };
        ShelterPlace(in, rows[0]);
        std::memcpy(rows[7], in.cameraRelativeView, sizeof(in.cameraRelativeView));
        dev->SetPixelShaderConstantF(9, &rows[0][0], 11);
        float rings[kMostPuddleSteps][4] = {};
        RingsAround(in, look, rings);
        dev->SetPixelShaderConstantF(20, &rings[0][0], kMostPuddleSteps);
        SampleFrom(dev, 0, depth.texture, D3DTADDRESS_CLAMP, D3DTEXF_POINT);
        BindShelter(dev, 1);
        SampleFrom(dev, 2, copied ? m_sceneCopy : nullptr, D3DTADDRESS_CLAMP, D3DTEXF_LINEAR);
        SampleFrom(dev, 3, remembered, D3DTADDRESS_WRAP, D3DTEXF_LINEAR);
        dev->SetSamplerState(3, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        DrawFullscreenTriangle(dev);
    }
    if (timed)
        m_wetGroundTimer.End();
    return depthReady || Skip("the depth could not be copied");
}

bool WeatherRenderer::RememberSurroundings(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                                           double now)
{
    m_surroundingsRest = !m_surroundingsRest && m_surroundings.MapFor(in.mapId, in.camPos, now);
    if (m_surroundingsRest)
        return true;
    D3DSURFACE_DESC depthDesc = {};
    float common[9][4];
    if (!depth.texture || FAILED(depth.texture->GetLevelDesc(0, &depthDesc)) || !EnsureShaders(dev) ||
        !BuildWorldConstants(in, depthDesc, kFarthestWeather, common))
        return Skip("no depth for the surroundings");
    ClientState client(dev, m_state);
    if (!client.Held() || !m_surroundings.Prepare(dev, kSurroundingsWidth))
        return Skip("no room for the surroundings");
    const bool timed = m_surroundingsTimer.Prepare(dev);
    if (timed)
        m_surroundingsTimer.Begin(dev);
    D3DSURFACE_DESC target = {};
    client.Target()->GetDesc(&target);
    IDirect3DSurface9* copy = nullptr;
    const bool copied = EnsureSceneCopy(dev, target) && SUCCEEDED(m_sceneCopy->GetSurfaceLevel(0, &copy)) &&
                        SUCCEEDED(dev->StretchRect(client.Target(), nullptr, copy, nullptr, D3DTEXF_NONE));
    SafeRelease(copy);
    if (copied)
    {
        client.KeepOnlyTheFirstTarget();
        dev->SetDepthStencilSurface(nullptr);
        SetDrawState(dev, in.viewport, false);
        dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetRenderState(D3DRS_COLORWRITEENABLE, kEveryChannel);
        dev->SetVertexShader(m_fullscreen);
        dev->SetVertexDeclaration(m_fullscreenLayout);
        dev->SetPixelShaderConstantF(0, &common[0][0], 9);
        float followed[4] = {};
        for (int axis = 0; axis < 3; ++axis)
            followed[axis] = in.cameraFocus[axis] - in.camPos[axis];
        followed[3] = std::max(-followed[2], kLeastHeightOverGround);
        dev->SetPixelShaderConstantF(9, followed, 1);
        dev->SetPixelShaderConstantF(16, in.cameraRelativeView, 4);
        SampleFrom(dev, 0, depth.texture, D3DTADDRESS_CLAMP, D3DTEXF_POINT);
        SampleFrom(dev, 1, m_sceneCopy, D3DTADDRESS_CLAMP, D3DTEXF_LINEAR);
        SampleFrom(dev, 2, nullptr, D3DTADDRESS_CLAMP, D3DTEXF_POINT);
        m_surroundings.Remember(dev, m_surroundingsShader, in.mapId, in.camPos, now);
    }
    if (timed)
        m_surroundingsTimer.End();
    return copied || Skip("the picture could not be copied");
}

bool WeatherRenderer::DrawSplashes(IDirect3DDevice9* dev, const FrameInputs& in, const PuddleSteps& steps, double now)
{
    if (!steps.AnyLive(now))
        return Skip("nobody steps into a puddle");
    if (!EnsureShaders(dev) || !EnsureDrops(dev))
        return false;
    ClientState client(dev, m_state);
    if (!client.Held())
        return Skip("the client's state could not be kept");
    const float* proj = in.glProjection;
    float rows[7][4] = {
        {proj[0], proj[5], proj[8], proj[9]},
        {0.5f * (1.0f + proj[10]), 0.5f * proj[14], 0.0f, 0.0f},
    };
    std::memcpy(rows[2], in.cameraRelativeView, sizeof(in.cameraRelativeView));
    rows[6][0] = kNarrowestInPixels / (std::fabs(proj[5]) * in.viewport.Height);
    float place[kMostPuddleSteps][4];
    float way[kMostPuddleSteps][4];
    StepsAround(in, steps, now, place, way);
    for (size_t i = 0; i < kMostPuddleSteps; ++i)
        way[i][2] *= steps.Steps()[i].drops;
    client.KeepOnlyTheFirstTarget();
    SetDrawState(dev, in.viewport, true);
    Blend(dev, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA);
    dev->SetVertexShader(m_splashVertices);
    dev->SetVertexDeclaration(m_dropLayout);
    dev->SetStreamSource(0, m_drops, 0, sizeof(DropCorner));
    dev->SetVertexShaderConstantF(0, &rows[0][0], 7);
    dev->SetVertexShaderConstantF(7, &place[0][0], kMostPuddleSteps);
    dev->SetVertexShaderConstantF(7 + kMostPuddleSteps, &way[0][0], kMostPuddleSteps);
    dev->SetPixelShader(m_splash);
    const Colour direct = FromArgb(in.directColor);
    const Colour ambient = FromArgb(in.ambientColor);
    const float colour[4] = {std::min(kDropBrightness * (direct.r + ambient.r), 1.0f),
                             std::min(kDropBrightness * (direct.g + ambient.g), 1.0f),
                             std::min(kDropBrightness * (direct.b + ambient.b), 1.0f), kDropOpacity};
    dev->SetPixelShaderConstantF(0, colour, 1);
    dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0, kSplashDrops * kCornersPerDrop / 3);
    return true;
}

void WeatherRenderer::DrawFlash(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                                const float (&common)[9][4], const BoltFlash& flash, float strength)
{
    dev->SetDepthStencilSurface(nullptr);
    SetDrawState(dev, in.viewport, false);
    dev->SetVertexShader(m_fullscreen);
    dev->SetVertexDeclaration(m_fullscreenLayout);
    dev->SetPixelShader(m_flash);
    dev->SetPixelShaderConstantF(0, &common[0][0], 9);
    SampleFrom(dev, 0, depth.texture, D3DTADDRESS_CLAMP, D3DTEXF_POINT);
    BindShelter(dev, 1);
    const float length = std::sqrt(1.0f + kBoltHeightInFlash * kBoltHeightInFlash);
    float rows[3][4] = {
        {},
        {},
        {flash.direction[0] / length, flash.direction[1] / length, kBoltHeightInFlash / length, 0.0f},
    };
    ShelterPlace(in, rows[0]);
    for (int channel = 0; channel < 3; ++channel)
        rows[1][channel] = kFlashColour[channel] + (1.0f - kFlashColour[channel]) * kWhitenedFlash;
    rows[1][3] = flash.strength * strength * kFlashMultiplies;
    dev->SetPixelShaderConstantF(9, &rows[0][0], 3);
    Blend(dev, D3DBLEND_DESTCOLOR, D3DBLEND_ONE);
    DrawFullscreenTriangle(dev);
    rows[1][3] = flash.strength * strength * kFlashAdds;
    dev->SetPixelShaderConstantF(10, rows[1], 1);
    Blend(dev, D3DBLEND_ONE, D3DBLEND_ONE);
    DrawFullscreenTriangle(dev);
}

void WeatherRenderer::DrawBolt(IDirect3DDevice9* dev, const FrameInputs& in, const LightningStorm& storm,
                               float strength)
{
    const std::vector<BoltVertex>& vertices = storm.Vertices();
    if (vertices.empty())
        return;
    const BoltFlash& flash = storm.Flash();
    D3DVIEWPORT9 behind = in.viewport;
    behind.MinZ = behind.MaxZ = kBehindEverything;
    SetDrawState(dev, behind, true);
    Blend(dev, D3DBLEND_ONE, D3DBLEND_ONE);
    const float* proj = in.glProjection;
    float rows[6][4] = {
        {proj[0], proj[5], proj[8], proj[9]},
        {flash.direction[0], flash.direction[1], kBoltDistance, 0.0f},
    };
    std::memcpy(rows[2], in.cameraRelativeView, sizeof(in.cameraRelativeView));
    dev->SetVertexShader(m_boltVertices);
    dev->SetVertexDeclaration(m_boltLayout);
    dev->SetVertexShaderConstantF(0, &rows[0][0], 6);
    dev->SetPixelShader(m_bolt);
    const float look[2][4] = {
        {flash.revealed, flash.fade, flash.fade * strength * kBoltBrightness, 0.0f},
        {kFlashColour[0], kFlashColour[1], kFlashColour[2], 0.0f},
    };
    dev->SetPixelShaderConstantF(0, &look[0][0], 2);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, static_cast<UINT>(vertices.size() / 3), vertices.data(),
                         sizeof(BoltVertex));
}

bool WeatherRenderer::DrawLightning(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                                    const LightningStorm& storm, float strength)
{
    if (!(storm.Flash().strength > 0.0f) || !(strength > 0.0f) || !m_shelter)
        return Skip("no lightning");
    D3DSURFACE_DESC depthDesc = {};
    float common[9][4];
    if (!depth.texture || FAILED(depth.texture->GetLevelDesc(0, &depthDesc)) || !EnsureShaders(dev) ||
        !BuildWorldConstants(in, depthDesc, kFarthestWeather, common))
        return Skip("no depth for the lightning");
    ClientState client(dev, m_state);
    if (!client.Held())
        return Skip("the client's state could not be kept");
    client.KeepOnlyTheFirstTarget();
    DrawBolt(dev, in, storm, strength);
    if (depth.Refresh(dev))
        DrawFlash(dev, depth, in, common, storm.Flash(), strength);
    return true;
}
