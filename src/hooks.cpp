#include "hooks.h"

#include "character_last.h"
#include "client_glue.h"
#include "client_ripple_sprites.h"
#include "config.h"
#include "cost_probe.h"
#include "d3d9_wrap.h"
#include "draw_order_survey.h"
#include "engine.h"
#include "engine_mirror.h"
#include "engine_footsteps.h"
#include "engine_particles.h"
#include "engine_weather.h"
#include "mirror_clipping.h"
#include "mirror_culling.h"
#include "fog_model.h"
#include "forever_look.h"
#include "gpu_parts.h"
#include "log.h"
#include "luxvelum_switch.h"
#include "overlay.h"
#include "ship_wakes.h"
#include "terrain_lighting.h"
#include "world_shadows.h"
#include "transparent_fog.h"
#include "water_classify.h"
#include "water_renderer.h"
#include "status_log.h"

#include <windows.h>

#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace
{
using GetProcAddressFn = FARPROC(WINAPI*)(HMODULE, LPCSTR);
using M2FogSetterFn = void(__cdecl*)(float start, float end, float exponent, const uint32_t* colour);
using WaterMaterialRenderFn = void(__thiscall*)(void* material, void* environment, void* geometry, void* aux,
                                                const float* cameraPosition, const float* world, const float* bounds,
                                                void* liquidSettings);

constexpr unsigned char kCallRel32Opcode = 0xE8;
constexpr uintptr_t kCallRel32Size = 5;
constexpr float kOutOfRangeStockFogStart = 50000.0f;
constexpr DWORD kConfigReloadIntervalMs = 1000;
constexpr int kEasternKingdomsMap = 0;
constexpr int kKalimdorMap = 1;
constexpr int kOutlandMap = 530;
constexpr int kNorthrendMap = 571;
constexpr size_t kDrawnWaterClassesTextSize = 64;
constexpr unsigned kFlatWavesBit = 1u << 31;
constexpr const char* kCameraUnderLiquid = "camera under liquid";
constexpr const char* kWorldNotCaptured = "the world render inputs were not captured";
constexpr const char* kInvalidFrameInputs = "invalid frame inputs";
constexpr const char* kSwitchedOff = "Luxvelum is switched off";
constexpr DWORD kTransparentFogStatsIntervalMs = 60000;
constexpr size_t kGlarePassEntryTextSize = 64;
constexpr double kPercent = 100.0;
constexpr unsigned kTerrainLightHoldFrames = 8;

uintptr_t g_worldRenderTarget = engine::kWorldRenderTarget;
uintptr_t g_opaqueM2PassTarget = engine::kOpaqueM2PassTarget;
uintptr_t g_liquidSurfaceTarget = engine::kLiquidSurfaceTarget;
FogDevice* g_liquidDepthWriteDevice = nullptr;
uintptr_t g_screenEffectsTarget = engine::kScreenEffectsTarget;
bool g_failed = false;
bool g_renderedLastFrame = false;
bool g_renderedThisFrame = false;
bool g_stockFogPushed = false;
engine::StockFog g_savedStockFog = {};
bool g_deviceChecked = false;
DWORD g_lastReload = 0;
const char* g_fogNotDrawnReason = "";
StatusLog g_fogLog;
StatusLog g_godRayLog;
StatusLog g_underwaterLog;
bool g_underwaterMediumDrawn = false;

uintptr_t g_m2BatchFogTarget = engine::kM2BatchFogTarget;
uintptr_t g_m2FogUploadTarget = engine::kM2FogUploadTarget;
uintptr_t g_glarePassTarget = engine::kGlarePassTarget;
uintptr_t g_worldTextDrawTarget = engine::kWorldTextDrawTarget;
int g_m2BatchFogObserved = 0;
bool g_transparentFogHooksInstalled = false;
bool g_particleOrigins = false;
uintptr_t g_modelOfBatch = 0;
bool g_objectFogPlacement = false;
bool g_transparentFogFailed = false;
StatusLog g_transparentFogLog;

constexpr int kObjectFogsPerFrame = 256;

struct CachedObjectFog
{
    bool fitted;
    ObjectFog fog;
};

struct TransparentFogFrame
{
    bool inWorld;
    bool pastLiquid;
    bool composited;
    bool drawnBeforeWorldText;
    bool armed;
    bool glareDrawn;
    bool glareReturned;
    StockFogFit fit;
    int objectCount;
    uintptr_t models[kObjectFogsPerFrame];
    CachedObjectFog objects[kObjectFogsPerFrame];
};

TransparentFogFrame g_transparentFog = {};

struct TransparentFogStats
{
    unsigned frames;
    unsigned earlyComposites;
    unsigned batchesBeforeLiquid;
    unsigned batchesAfterLiquid;
    unsigned batchesOutsideWorld;
    unsigned batchesRewritten;
    unsigned lightingColours;
    unsigned additiveColours;
    unsigned modulateColours;
    unsigned modulate2xColours;
    unsigned otherColours;
    unsigned linearExponents;
    unsigned lowerExponents;
    unsigned higherExponents;
    float lowestExponent;
    float highestExponent;
    unsigned glareDrawnEarly;
    unsigned glareCallsPassed;
    unsigned glareCallsSkipped;
    unsigned unfoggedBatches;
    unsigned unfoggedBatchesFogged;
    unsigned worldTextBeforeGlare;
    unsigned batchesFoggedAtTheirModel;
    unsigned objectsOffCamera;
};

TransparentFogStats g_transparentFogStats = {};
DrawOrderSurvey g_drawOrderSurvey;
CharacterModels g_characterModels;

using OpaqueListDrawFn = void(__thiscall*)(void* state, uint32_t pass, const void* elements, const uint32_t* indices,
                                           uint32_t count);

constexpr uint32_t kOpaquePass = 0;
constexpr DWORD kCharacterLastStatsIntervalMs = 30000;

uintptr_t g_opaqueListDrawTarget = kOpaqueListDraw;
bool g_characterLastInstalled = false;
bool g_opaqueMaterialsReadable = false;
bool g_drawingWorldModels = false;

struct CharacterLastList
{
    CharacterLastRefusal refusal;
    std::vector<uint32_t> others;
    std::vector<uint32_t> character;
    std::vector<uint32_t> cutouts;
    bool cutoutsApart;
};

struct CharacterLastPass
{
    CharacterLastList lists[2];
    std::vector<OpaqueElement> described;
    bool keepsGroundDepth;
};

struct CharacterLastStats
{
    unsigned passes;
    unsigned wholly;
    unsigned partly;
    unsigned refusals[kCharacterLastRefusals];
    unsigned lastMoved;
    unsigned lastRoots;
    unsigned lastAttached;
    unsigned raySourcesTaken;
    unsigned raySourcesSkipped;
    const char* lastRaySourceSkip;
    unsigned groundDepthsKept;
    unsigned groundDepthsSkipped;
    unsigned lastCutouts;
    unsigned cutoutListsLeft;
    bool firstMoveLogged;
};

CharacterLastPass g_characterLastPass;
CharacterLastStats g_characterLastStats = {};
DWORD g_characterLastStatsTicks = 0;
DWORD g_transparentFogStatsTicks = 0;
bool g_transparentFogStatsDue = false;

constexpr DWORD kMirrorKeptLogIntervalMs = 60000;
constexpr float kFarthestLoggedYards = 9999.0f;
constexpr float kLoggedHillYards = 150.0f;
constexpr size_t kMostWatersInView = 4096;

struct WaterMirrorState
{
    MirrorPlanePicker picker;
    std::vector<WaterBox> waters;
    std::vector<WaterBox> buildings;
    MirrorSight sight;
    MirrorSight cameraSight;
    bool keepsMore = false;
    bool cameraKnown = false;
    bool clippingHooked = false;
    double drawSeconds = 0.0;
    double drawSecondsThisFrame = 0.0;
    bool hooked = false;
    bool failed = false;
    bool planeKnown = false;
    bool planePicked = false;
    float planeHeight = 0.0f;
    bool logged = false;
    bool modelsLogged = false;
    bool takesModels = false;
    float modelProjection[16] = {};
    bool cullingHooked = false;
    unsigned framesKept = 0;
    unsigned framesDrawn = 0;
    unsigned framesWithWater = 0;
    DWORD keptLogTicks = 0;
};

int g_mirroring = 0;
uintptr_t g_waterPassTarget = engine::kWaterPassTarget;
bool g_waterHooksInstalled = false;
bool g_waterFailed = false;
bool g_waterFaultLogged = false;
bool g_waterPassBeginReusesArgumentSlot = false;
FogDevice* g_waterPassDevice = nullptr;
FogDevice* g_waterResourcesDevice = nullptr;
bool g_waterPassRanThisFrame = false;
WaterMirrorState g_mirror;
bool g_waterShadedThisFrame = false;
bool g_waterRipplesAvailable = true;
unsigned g_waterClassesThisPass = 0;
bool g_classifyingUnderWater = false;
unsigned g_underwaterDraws[kWaterClassCount] = {};
WaterClass g_underwaterClass = WaterClass::Lake;
WaterFrameStatus g_waterStatus = {false, "waiting for the world to render"};
StatusLog g_waterLog;
unsigned g_drawnWaterClassesTextMask = 0;
char g_drawnWaterClassesText[kDrawnWaterClassesTextSize] = "";

uintptr_t ExportedGetProcAddress(const char* moduleName)
{
    HMODULE module = GetModuleHandleA(moduleName);
    return module ? reinterpret_cast<uintptr_t>(GetProcAddress(module, "GetProcAddress")) : 0;
}

const char* DescribeGetProcAddressSlot(GetProcAddressSlotHolds holds)
{
    return holds == GetProcAddressSlotHolds::LoaderThunk ? "the loader thunk" : "the resolved GetProcAddress";
}

FARPROC WINAPI GetProcAddressFilter(HMODULE module, LPCSTR name)
{
    FARPROC proc = GetProcAddress(module, name);
    if (!proc || !name || IS_INTRESOURCE(name))
        return proc;
    if (std::strcmp(name, "Direct3DCreate9") == 0)
    {
        HMODULE pinned = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           reinterpret_cast<LPCSTR>(proc), &pinned);
        SetRealDirect3DCreate9(reinterpret_cast<Direct3DCreate9Fn>(proc));
        VF_LOG_INFO("Direct3DCreate9 resolved at %p; wrapping", reinterpret_cast<void*>(proc));
        return reinterpret_cast<FARPROC>(&WrappedDirect3DCreate9);
    }
    if (std::strcmp(name, "Direct3DCreate9Ex") == 0)
        VF_LOG_INFO("Direct3DCreate9Ex requested; the D3D9Ex path is not wrapped (fog unavailable with gxApi d3d9ex)");
    return proc;
}

FogDevice* GameFogDevice()
{
    void* game = engine::GameD3DDevice();
    FogDevice* device = WrapperOrLatestFogDevice(game);
    if (!g_deviceChecked && device)
    {
        g_deviceChecked = true;
        if (!IsWrapperOf(device, game))
            VF_LOG_ERROR("the client's D3D device %p is not a fog wrapper; using the latest fog device", game);
    }
    return device;
}

struct WorldClient
{
    FogDevice* (*device)();
    void (*captureOpaqueState)(IDirect3DDevice9* device);
    bool (*worldCaptured)();
    bool (*frameInputs)(FrameInputs& in, bool withPointLights, const PointLightUpload& upload);
    bool (*cameraInLiquid)();
    engine::StockFog (*readStockFog)();
    void (*writeStockFog)(const engine::StockFog& fog);
    void (*endWorld)();
    bool (*glowScreenEffectRuns)();
    MapPlace (*place)();
};

void CaptureGameOpaqueState(IDirect3DDevice9* device)
{
    engine::CaptureOpaqueState(device);
}

MapPlace GameCameraPlace()
{
    float position[3];
    if (!engine::ReadCameraPosition(position))
        position[1] = std::numeric_limits<float>::quiet_NaN();
    return PlaceOf(engine::CurrentMapId(), position);
}

const WorldClient kGameWorldClient = {&GameFogDevice,
                                      &CaptureGameOpaqueState,
                                      &engine::HasOpaqueState,
                                      &engine::BuildFrameInputs,
                                      &engine::CameraInLiquid,
                                      &engine::ReadStockFog,
                                      &engine::WriteStockFog,
                                      &engine::ClearOpaqueState,
                                      &engine::GlowScreenEffectRuns,
                                      &GameCameraPlace};

FrameInputs g_testWorldFrame = {};
bool g_testGlowScreenEffectRuns = false;
engine::StockFog g_testStockFog = {};

void CaptureTestOpaqueState(IDirect3DDevice9* device)
{
    engine::CaptureOpaqueState(device, g_testWorldFrame.cameraRelativeView, g_testWorldFrame.glProjection);
}

bool TestFrameInputsInCapturedViewport(FrameInputs& in, bool, const PointLightUpload&)
{
    D3DVIEWPORT9 viewport = {};
    if (!engine::OpaqueViewport(viewport))
        return false;
    in = g_testWorldFrame;
    in.viewport = viewport;
    return true;
}

bool TestWorldCaptured()
{
    return true;
}

bool TestFrameInputs(FrameInputs& in, bool, const PointLightUpload&)
{
    in = g_testWorldFrame;
    return true;
}

bool TestCameraInLiquid()
{
    return g_testWorldFrame.inLiquid;
}

engine::StockFog TestReadStockFog()
{
    return g_testStockFog;
}

void TestWriteStockFog(const engine::StockFog& fog)
{
    g_testStockFog = fog;
}

void TestEndWorld()
{
}

bool TestGlowScreenEffectRuns()
{
    return g_testGlowScreenEffectRuns;
}

MapPlace TestCameraPlace()
{
    return CameraPlace(g_testWorldFrame);
}

const WorldClient kTestOpaqueCaptureClient = {&LatestFogDevice,
                                              &CaptureTestOpaqueState,
                                              &engine::HasOpaqueState,
                                              &TestFrameInputsInCapturedViewport,
                                              &TestCameraInLiquid,
                                              &TestReadStockFog,
                                              &TestWriteStockFog,
                                              &engine::ClearOpaqueState,
                                              &TestGlowScreenEffectRuns,
                                              &TestCameraPlace};
const WorldClient kTestFogClient = {&LatestFogDevice,
                                    &CaptureTestOpaqueState,
                                    &TestWorldCaptured,
                                    &TestFrameInputs,
                                    &TestCameraInLiquid,
                                    &TestReadStockFog,
                                    &TestWriteStockFog,
                                    &TestEndWorld,
                                    &TestGlowScreenEffectRuns,
                                    &TestCameraPlace};
const WorldClient* g_worldClient = &kGameWorldClient;

bool FogDrawsInPlaceOfStockFog()
{
    return !g_failed && !LuxvelumSwitchedOff() && g_renderedLastFrame && GlobalConfig().Get().stockFog == 1 &&
           !g_worldClient->cameraInLiquid() && g_worldClient->device();
}

void PushStockFogOutOfRange()
{
    g_savedStockFog = g_worldClient->readStockFog();
    engine::StockFog outOfRange;
    for (int group = 0; group < engine::kDayNightFogGroupCount; ++group)
    {
        outOfRange.start[group] = kOutOfRangeStockFogStart;
        outOfRange.end[group] = kOutOfRangeStockFogStart * 2.0f;
    }
    g_worldClient->writeStockFog(outOfRange);
    g_stockFogPushed = true;
}

void RestorePushedStockFog()
{
    if (!g_stockFogPushed)
        return;
    g_worldClient->writeStockFog(g_savedStockFog);
    g_stockFogPushed = false;
}

struct TerrainLightField
{
    bool hooked = false;
    bool failed = false;
    bool lit = false;
    unsigned framesUnread = kTerrainLightHoldFrames;
    std::vector<LocalPointLight> captured;
    std::vector<TerrainPointLight> lights;
};

TerrainLightField g_terrainLights;

void GatherTerrainLights()
{
    ClearTerrainChunkLights();
    const Config& cfg = GlobalConfig().Get();
    g_terrainLights.lit = g_terrainLights.hooked && !g_terrainLights.failed && cfg.enable && cfg.terrainLights &&
                          !LuxvelumSwitchedOff();
    if (!g_terrainLights.lit)
        return;
    const bool read = engine::ReadEnabledPointLights(g_terrainLights.captured);
    if (read)
        g_terrainLights.lights = TerrainPointLightsOf(g_terrainLights.captured);
    g_terrainLights.framesUnread = read ? 0 : std::min(g_terrainLights.framesUnread + 1, kTerrainLightHoldFrames);
    g_terrainLights.lit = g_terrainLights.framesUnread < kTerrainLightHoldFrames;
}

template <typename Value>
void CopyFromClient(Value& value, uintptr_t address)
{
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
}

void FollowClientShadows()
{
    const Config& cfg = GlobalConfig().Get();
    if (WorldShadowsAwaited() || DrawnWorldShadows() || !cfg.enable || LuxvelumSwitchedOff() ||
        !(cfg.fogShadows > 0.0f || cfg.waterShadows > 0.0f))
        return;
    int paused = 0;
    int level = 0;
    CopyFromClient(paused, engine::kClientShadowsPaused);
    CopyFromClient(level, engine::kClientShadowLevel);
    if (paused || level < engine::kFirstCascadedShadowLevel)
        return;
    WorldShadowTransforms transforms;
    TerrainView view;
    CopyFromClient(transforms, engine::kClientShadowTransforms);
    CopyFromClient(view.origin, engine::kTerrainShaderOrigin);
    CopyFromClient(view.rotation, engine::kTerrainShaderConstants);
    AwaitWorldShadows(transforms, view);
}

void LightTerrainChunk(uintptr_t renderChunk)
{
    const PartClock clock(CostPart::GroundLights);
    ClearTerrainChunkLights();
    if (!g_terrainLights.lit)
        return;
    TerrainChunk chunk;
    TerrainView view;
    float clientLight[4];
    CopyFromClient(chunk, renderChunk + engine::kTerrainChunkSphere);
    CopyFromClient(view.origin, engine::kTerrainShaderOrigin);
    CopyFromClient(view.rotation, engine::kTerrainShaderConstants);
    CopyFromClient(clientLight, engine::kTerrainFirstLight);
    const TerrainChunkLights lights = LightsOnChunk(g_terrainLights.lights, chunk, view);
    if (lights.count > 0 || clientLight[3] > 0.0f)
        SetTerrainChunkLights(lights);
}

bool TransparentFogStatsCounted()
{
    return g_transparentFogHooksInstalled && LogEnabled(LogLevel::Debug) && !LuxvelumSwitchedOff();
}

void ObserveM2BatchFog()
{
    const bool observed =
        g_transparentFog.armed || TransparentFogStatsCounted() || g_drawOrderSurvey.Surveying();
    g_m2BatchFogObserved = observed ? 1 : 0;
}

void DisarmTransparentFog()
{
    g_transparentFog.armed = false;
    StopSoftParticles(g_worldClient->device());
    ObserveM2BatchFog();
}

void ResetTransparentFogFrame()
{
    g_transparentFog = {};
    g_transparentFog.inWorld = true;
    ObserveM2BatchFog();
}

void LeaveTransparentFogWorld()
{
    g_transparentFog.inWorld = false;
    g_transparentFog.pastLiquid = false;
    DisarmTransparentFog();
}

void RefreshCharacterModels()
{
    float focus[3] = {};
    const bool focusReadable = engine::ReadCameraFocus(focus);
    g_characterModels.BeginFrame(focus, focusReadable);
}

void KeepTheMirroredWorldVisible(FogDevice* device);

void OnFrameBegin()
{
    g_renderedThisFrame = false;
    g_drawOrderSurvey.BeginFrame(GetTickCount(), g_transparentFogHooksInstalled && g_objectFogPlacement &&
                                                     LogEnabled(LogLevel::Debug));
    RefreshCharacterModels();
    ForgetGodRaySourceBeforeTheCharacter(g_worldClient->device());
    StartWaterFrame(g_worldClient->device());
    KeepTheMirroredWorldVisible(g_worldClient->device());
    ResetTransparentFogFrame();
    GatherTerrainLights();
    ReleaseWorldShadows();
    ArmLavaMotion(g_worldClient->device(), LuxvelumSwitchedOff() ? 0.0f : GlobalConfig().Get().lavaMotion);
    if (FogDrawsInPlaceOfStockFog())
        PushStockFogOutOfRange();
}

void OnLiquidSurfaceBegin()
{
    if (g_failed || LuxvelumSwitchedOff() || !g_renderedLastFrame || !GlobalConfig().Get().liquidDepth)
        return;
    g_liquidDepthWriteDevice = GameFogDevice();
    ForceDepthWrite(g_liquidDepthWriteDevice, true);
}

void OnLiquidSurfaceEnd()
{
    ForceDepthWrite(g_liquidDepthWriteDevice, false);
    g_liquidDepthWriteDevice = nullptr;
}

const char* GlarePassEntryText()
{
    static char text[kGlarePassEntryTextSize] = "";
    engine::DescribeGlarePassEntry(text, sizeof(text));
    return text;
}

double Share(unsigned part, unsigned whole)
{
    return whole ? kPercent * part / whole : 0.0;
}

void LogTransparentFogStats(const TransparentFogStats& s)
{
    const unsigned batches = s.batchesBeforeLiquid + s.batchesAfterLiquid + s.batchesOutsideWorld;
    VF_LOG_DEBUG("transparent fog: %u frames, %u early composites; M2 batch fog %u before the liquid end, %u after, "
                 "%u outside the world render, %u rewritten; colours lighting %.1f%%, black %.1f%%, white %.1f%%, "
                 "grey %.1f%%, other %.1f%%; %u unfogged M2 batches, %u fogged by the fit; %u batches fogged at "
                 "their model, %u models left to the line",
                 s.frames, s.earlyComposites, s.batchesBeforeLiquid, s.batchesAfterLiquid, s.batchesOutsideWorld,
                 s.batchesRewritten,
                 Share(s.lightingColours, batches), Share(s.additiveColours, batches),
                 Share(s.modulateColours, batches), Share(s.modulate2xColours, batches),
                 Share(s.otherColours, batches), s.unfoggedBatches, s.unfoggedBatchesFogged,
                 s.batchesFoggedAtTheirModel, s.objectsOffCamera);
    VF_LOG_DEBUG("  fog exponent 1: %.1f%%, below 1: %.1f%%, above 1: %.1f%% (lowest %.3f, highest %.3f); glare pass "
                 "%u drawn before the fog, %u at its own call, %u own calls skipped; 0x%08X holds %s; %u world texts "
                 "before the glare",
                 Share(s.linearExponents, batches), Share(s.lowerExponents, batches),
                 Share(s.higherExponents, batches), batches ? s.lowestExponent : 0.0f,
                 batches ? s.highestExponent : 0.0f, s.glareDrawnEarly, s.glareCallsPassed, s.glareCallsSkipped,
                 static_cast<unsigned>(engine::kGlarePassTarget), GlarePassEntryText(), s.worldTextBeforeGlare);
    const SoftParticleStats particles = TakeSoftParticleStats(g_worldClient->device());
    VF_LOG_DEBUG("  soft particles: %u draws faded, %u worn by a unit left as they are, %u left hard%s%s",
                 particles.faded, particles.worn, particles.hard, particles.hard ? ", last because " : "",
                 particles.hardReason);
}

void LogTransparentFogStatsWhenDue()
{
    if (!TransparentFogStatsCounted())
    {
        g_transparentFogStats = {};
        g_transparentFogStatsTicks = 0;
        return;
    }
    ++g_transparentFogStats.frames;
    const DWORD now = GetTickCount();
    if (!g_transparentFogStatsTicks)
        g_transparentFogStatsTicks = now;
    if (!g_transparentFogStatsDue && now - g_transparentFogStatsTicks < kTransparentFogStatsIntervalMs)
        return;
    g_transparentFogStatsDue = false;
    g_transparentFogStatsTicks = now;
    LogTransparentFogStats(g_transparentFogStats);
    g_transparentFogStats = {};
}

void LogCharacterLastStatsWhenDue()
{
    if (!g_characterLastInstalled)
        return;
    const DWORD now = GetTickCount();
    if (now - g_characterLastStatsTicks < kCharacterLastStatsIntervalMs)
        return;
    g_characterLastStatsTicks = now;
    CharacterLastStats& s = g_characterLastStats;
    if (!s.passes)
        return;
    VF_LOG_INFO("own character drawn last in %u of %u opaque M2 passes, partly in %u; last pass moved %u elements of "
                "%u root and %u attached models; lists left as built: %u without the character, %u split groups, %u "
                "merging neighbours, %u unreadable",
                s.wholly, s.passes, s.partly, s.lastMoved, s.lastRoots, s.lastAttached,
                s.refusals[static_cast<int>(CharacterLastRefusal::NoCharacterElements)],
                s.refusals[static_cast<int>(CharacterLastRefusal::SplitGroup)],
                s.refusals[static_cast<int>(CharacterLastRefusal::MergingNeighbour)],
                s.refusals[static_cast<int>(CharacterLastRefusal::UnreadableElement)]);
    VF_LOG_INFO("  god ray source taken before the own character in %u frames, skipped in %u%s%s", s.raySourcesTaken,
                s.raySourcesSkipped, s.raySourcesSkipped ? ", last because " : "",
                s.raySourcesSkipped && s.lastRaySourceSkip ? s.lastRaySourceSkip : "");
    if (s.groundDepthsKept || s.groundDepthsSkipped)
        VF_LOG_INFO("  depth for the shore foam kept before the plants in %u frames, skipped in %u; last frame drew %u "
                    "cut-out elements after it; lists whose cut-outs stayed in place: %u",
                    s.groundDepthsKept, s.groundDepthsSkipped, s.lastCutouts, s.cutoutListsLeft);
    const bool logged = s.firstMoveLogged;
    s = {};
    s.firstMoveLogged = logged;
}

void OnFrameEnd()
{
    LogCharacterLastStatsWhenDue();
    OnLiquidSurfaceEnd();
    LeaveTransparentFogWorld();
    RestorePushedStockFog();
    g_renderedLastFrame = g_renderedThisFrame;
    LogTransparentFogStatsWhenDue();
}

void ReloadConfigAfterInterval()
{
    DWORD now = GetTickCount();
    if (now - g_lastReload > kConfigReloadIntervalMs)
    {
        g_lastReload = now;
        GlobalConfig().ReloadIfChanged();
    }
}

void SwitchOnWhenNothingCouldSwitchItOn()
{
    if (!LuxvelumSwitchFlippedOff() || OverlayCanSwitchLuxvelumOn())
        return;
    SwitchLuxvelumOn();
    VF_LOG_INFO("Luxvelum switched on because neither ToggleKey nor the settings window could switch it on again");
}

void FollowLuxvelumSwitch()
{
    SwitchOnWhenNothingCouldSwitchItOn();
    if (LatchLuxvelumSwitch())
        VF_LOG_INFO(LuxvelumSwitchedOff() ? "Luxvelum switched off; the client draws its own fog, water and glow"
                                          : "Luxvelum switched on again");
    if (LuxvelumSwitchedOff())
        ReloadConfigAfterInterval();
}

void UseClientFogRangeInsteadOfPushed(FrameInputs& in)
{
    in.fogStart = g_savedStockFog.start[engine::kFrameInputsFogGroup];
    in.fogEnd = g_savedStockFog.end[engine::kFrameInputsFogGroup];
}

void UseDeliveredGlow(FrameInputs& in)
{
    float delivered = 0.0f;
    if (DeliveredGlowThisFrame(delivered))
        in.clientGlowAmount = !in.inLiquid && g_worldClient->glowScreenEffectRuns() ? delivered : 0.0f;
}

struct WaterClient
{
    FogDevice* (*device)();
    bool (*frameInputs)(FrameInputs& in);
    bool (*waterInputs)(WaterInputs& water);
    void (*contacts)(const FrameInputs& in, WaterContactFrame& out);
    bool (*contactsSupported)();
    void (*ships)(const FrameInputs& in, WaterShipFrame& out);
    WaterClass (*classify)(const void* liquidSettings);
    WaterClass (*cameraLiquid)();
};

bool GameWaterFrameInputs(FrameInputs& in)
{
    if (!engine::BuildFrameInputs(in, false, {}))
        return false;
    if (g_stockFogPushed)
        UseClientFogRangeInsteadOfPushed(in);
    return true;
}

bool GameWaterInputs(WaterInputs& water)
{
    if (!engine::BuildWaterInputs(water))
        return false;
    water.stockFogApplies = !g_stockFogPushed;
    return true;
}

void GameWaterContacts(const FrameInputs& in, WaterContactFrame& out)
{
    engine::CaptureWaterContacts(in.camTarget, out);
}

void GameWaterShips(const FrameInputs& in, WaterShipFrame& out)
{
    engine::CaptureWaterShips(in.camTarget, kShipWakeRange, out);
}

const WaterClient kGameWaterClient = {&GameFogDevice,
                                      &GameWaterFrameInputs,
                                      &GameWaterInputs,
                                      &GameWaterContacts,
                                      &engine::WaterContactsSupported,
                                      &GameWaterShips,
                                      &engine::ClassifyWaterSettings,
                                      &engine::ClassifyCameraLiquid};

FrameInputs g_testWaterFrame = {};
WaterInputs g_testWaterInputs = {};

bool TestWaterFrameInputs(FrameInputs& in)
{
    in = g_testWaterFrame;
    return true;
}

bool TestWaterInputs(WaterInputs& water)
{
    water = g_testWaterInputs;
    return true;
}

unsigned g_testWaterContactReads = 0;
bool g_testWaterContactsRefused = false;

void TestWaterContacts(const FrameInputs&, WaterContactFrame& out)
{
    out = g_testWaterInputs.contacts;
    ++g_testWaterContactReads;
}

bool TestWaterContactsSupported()
{
    return !g_testWaterContactsRefused;
}

void TestWaterShips(const FrameInputs&, WaterShipFrame& out)
{
    out = g_testWaterInputs.ships;
}

WaterClass TestWaterClass(const void* liquidSettings)
{
    return liquidSettings ? static_cast<WaterClass>(*static_cast<const int*>(liquidSettings)) : WaterClass::None;
}

WaterClass TestCameraLiquid()
{
    return WaterClass::None;
}

const WaterClient kTestWaterClient = {&LatestFogDevice,   &TestWaterFrameInputs,       &TestWaterInputs,
                                      &TestWaterContacts, &TestWaterContactsSupported, &TestWaterShips,
                                      &TestWaterClass,    &TestCameraLiquid};
const WaterClient* g_waterClient = &kGameWaterClient;

void RecordFogFrame(bool rendered, bool cameraUnderLiquid, const char* skip)
{
    if (rendered)
    {
        g_fogNotDrawnReason = "";
        g_fogLog.Drawn();
        return;
    }
    if (cameraUnderLiquid)
    {
        g_fogNotDrawnReason = kCameraUnderLiquid;
        const StatusLogLine line = g_fogLog.Idle(kCameraUnderLiquid);
        if (line.write)
            LogWrite(line.level, "fog idle: %s%s", kCameraUnderLiquid,
                     line.level == LogLevel::Info ? " (repeats are logged at LogLevel 2)" : "");
        return;
    }
    g_fogNotDrawnReason = skip;
    const StatusLogLine line = g_fogLog.Skip(skip);
    if (line.write)
        LogWrite(line.level, "fog skipped: %s", skip);
}

struct FogAttempt
{
    bool tried;
    bool rendered;
    bool cameraUnderLiquid;
    const char* skip;
};

struct WorldFogInputs
{
    bool valid;
    bool cameraUnderLiquid;
    FrameInputs in;
};

WorldFogInputs ReadWorldFogInputs(const Config& cfg)
{
    const PartClock clock(CostPart::FrameInputs);
    WorldFogInputs world = {};
    const PointLightUpload upload = LocalLightUpload(cfg, g_worldClient->place());
    world.valid = g_worldClient->frameInputs(world.in, cfg.localLights, upload);
    if (g_stockFogPushed)
        UseClientFogRangeInsteadOfPushed(world.in);
    UseDeliveredGlow(world.in);
    world.cameraUnderLiquid = world.valid && world.in.inLiquid;
    return world;
}

void FollowTheCameraLiquid()
{
    const WaterClass camera = g_waterClient->cameraLiquid();
    if (camera != WaterClass::None)
        g_underwaterClass = camera;
}

void DrawUnderwaterMedium(FogDevice* device, const FrameInputs& in, const Config& cfg)
{
    FollowTheCameraLiquid();
    WaterInputs water = {};
    const char* skip = "the client's water colours are unavailable";
    const bool drawn = g_waterClient->waterInputs(water) &&
                       ShadeUnderwaterMedium(device, in, water, cfg, g_underwaterClass, &skip);
    if (drawn)
    {
        if (!g_underwaterMediumDrawn)
            VF_LOG_INFO("under water: the %s medium is drawn over the stock fog %08X from %.1f to %.1f yd",
                        WaterClassLabel(g_underwaterClass), in.fogColor, in.fogStart, in.fogEnd);
        g_underwaterMediumDrawn = true;
        g_underwaterLog.Drawn();
        return;
    }
    g_underwaterMediumDrawn = false;
    const StatusLogLine line = g_underwaterLog.Skip(skip);
    if (line.write)
        LogWrite(line.level, "under water: the water medium was skipped: %s", skip);
}

void DrawUnderwaterMediumWhenDiving(FogDevice* device, const WorldFogInputs& world, const Config& cfg)
{
    if (!world.valid || !world.in.inLiquid || !cfg.underwaterMedium || g_failed || LuxvelumSwitchedOff())
    {
        g_underwaterMediumDrawn = false;
        return;
    }
    DrawUnderwaterMedium(device, world.in, cfg);
}

FogAttempt RenderWorldFogFrom(FogDevice* device, const WorldFogInputs& world, const Config& cfg, FogPass pass)
{
    const char* skip = kInvalidFrameInputs;
    const bool rendered =
        world.valid && !world.cameraUnderLiquid && RenderFog(device, world.in, cfg, pass, &skip);
    if (pass == FogPass::WholeFrame)
        DrawUnderwaterMediumWhenDiving(device, world, cfg);
    return {true, rendered, world.cameraUnderLiquid, skip};
}

FogAttempt RenderWorldFog(FogDevice* device, FogPass pass)
{
    if (!device || !g_worldClient->worldCaptured())
        return {false, false, false, ""};

    ReloadConfigAfterInterval();

    const Config& cfg = GlobalConfig().Get();
    return RenderWorldFogFrom(device, ReadWorldFogInputs(cfg), cfg, pass);
}

void RecordFogAttempt(const FogAttempt& attempt)
{
    g_renderedThisFrame = attempt.rendered;
    RecordFogFrame(attempt.rendered, attempt.cameraUnderLiquid, attempt.skip);
}

bool RenderCurrentWorldFog(FogDevice* device)
{
    const FogAttempt attempt = RenderWorldFog(device, FogPass::WholeFrame);
    if (attempt.tried)
        RecordFogAttempt(attempt);
    return attempt.tried;
}

void RenderGodRaysOverTheWorld(FogDevice* device)
{
    const char* skip = "";
    if (RenderGodRaysAfterWorld(device, &skip))
    {
        g_godRayLog.Drawn();
        return;
    }
    const StatusLogLine line = g_godRayLog.Skip(skip);
    if (line.write)
        LogWrite(line.level, "god rays after the world skipped: %s", skip);
}

const char* EarlyCompositeBlocked(const Config& cfg)
{
    if (!cfg.transparentFog)
        return "TransparentFog=0";
    if (!g_transparentFogHooksInstalled)
        return "its hooks are not installed";
    if (g_transparentFogFailed)
        return "it stopped after an exception";
    if (!g_stockFogPushed)
        return "the stock fog is not replaced in this frame";
    if (cfg.debugView != 0)
        return "a debug view is shown";
    if (cfg.sunMarker)
        return "the sun marker is shown";
    if (g_worldClient->cameraInLiquid())
        return kCameraUnderLiquid;
    return nullptr;
}

void NoteEarlyCompositeBlocked(const Config& cfg, const char* blocked)
{
    if (!cfg.transparentFog)
        return;
    const StatusLogLine line = g_transparentFogLog.Idle(blocked);
    if (line.write)
        LogWrite(line.level, "transparent fog: the fog is drawn after the world because %s%s", blocked,
                 line.level == LogLevel::Info ? " (repeats are logged at LogLevel 2)" : "");
}

void NoteEarlyCompositeSkipped(const char* reason)
{
    const StatusLogLine line = g_transparentFogLog.Skip(reason);
    if (line.write)
        LogWrite(line.level, "transparent fog: the early composite was skipped: %s; the fog is drawn after the world",
                 reason);
}

const char* EarlyCompositeUnready(FogDevice* device, const WorldFogInputs& world)
{
    if (!world.valid)
        return kInvalidFrameInputs;
    if (world.cameraUnderLiquid)
        return kCameraUnderLiquid;
    const char* skip = "";
    return FogReadyToRender(device, world.in.viewport, &skip) ? nullptr : skip;
}

void DrawGlareBeforeTheFog()
{
    g_transparentFog.glareDrawn = true;
    ++g_transparentFogStats.glareDrawnEarly;
    reinterpret_cast<void(__cdecl*)()>(g_glarePassTarget)();
}

void ArmTransparentFog(FogDevice* device)
{
    g_transparentFog.composited = true;
    g_transparentFog.fit = LastStockFogFit(device);
    g_transparentFog.armed = true;
    ++g_transparentFogStats.earlyComposites;
    ObserveM2BatchFog();
}

void OnTransparentsBegin()
{
    const PartClock clock(CostPart::FogPasses);
    g_transparentFog.pastLiquid = true;
    g_drawOrderSurvey.EnterStage(DrawStage::AfterTheLiquid);
    if (g_failed)
        return;
    ReloadConfigAfterInterval();
    if (LuxvelumSwitchedOff())
        return;
    const Config& cfg = GlobalConfig().Get();
    const char* blocked = EarlyCompositeBlocked(cfg);
    FogDevice* device = blocked ? nullptr : g_worldClient->device();
    if (!blocked && !device)
        blocked = "there is no fog device";
    if (blocked)
    {
        NoteEarlyCompositeBlocked(cfg, blocked);
        return;
    }
    if (!g_worldClient->worldCaptured())
    {
        NoteEarlyCompositeSkipped(kWorldNotCaptured);
        return;
    }
    ForeverLookBeforeEarlyFog();
    const WorldFogInputs world = ReadWorldFogInputs(cfg);
    if (const char* unready = EarlyCompositeUnready(device, world))
    {
        NoteEarlyCompositeSkipped(unready);
        return;
    }
    DrawGlareBeforeTheFog();
    const FogAttempt attempt = RenderWorldFogFrom(device, world, cfg, FogPass::BeforeTransparents);
    if (!attempt.rendered)
    {
        NoteEarlyCompositeSkipped(attempt.skip);
        return;
    }
    g_transparentFogLog.Drawn();
    RecordFogAttempt(attempt);
    ArmTransparentFog(device);
}

void CountM2BatchFog(const M2BatchFogArgs& args)
{
    TransparentFogStats& s = g_transparentFogStats;
    const unsigned batches = s.batchesBeforeLiquid + s.batchesAfterLiquid + s.batchesOutsideWorld;
    if (!g_transparentFog.inWorld)
        ++s.batchesOutsideWorld;
    else
        ++(g_transparentFog.pastLiquid ? s.batchesAfterLiquid : s.batchesBeforeLiquid);
    const uint32_t colour = args.colour ? *args.colour : kAdditiveFogColour;
    if (UsesLightingFogColour(colour))
        ++s.lightingColours;
    else if (colour == kAdditiveFogColour)
        ++s.additiveColours;
    else if (colour == kModulateFogColour)
        ++s.modulateColours;
    else if (colour == kModulate2xFogColour)
        ++s.modulate2xColours;
    else
        ++s.otherColours;
    if (args.exponent == kLinearStockFogExponent)
        ++s.linearExponents;
    else if (args.exponent < kLinearStockFogExponent)
        ++s.lowerExponents;
    else
        ++s.higherExponents;
    s.lowestExponent = batches ? std::min(s.lowestExponent, args.exponent) : args.exponent;
    s.highestExponent = batches ? std::max(s.highestExponent, args.exponent) : args.exponent;
}

ObjectBounds BoundsOf(const engine::M2ModelPlacement& placement)
{
    ObjectBounds bounds;
    std::memcpy(bounds.origin, placement.world, sizeof(bounds.origin));
    std::memcpy(bounds.centre, placement.centre, sizeof(bounds.centre));
    bounds.radius = placement.radius;
    return bounds;
}

const ObjectFog* ObjectFogOf(const void* batch)
{
    engine::M2ModelPlacement placement;
    if (!g_objectFogPlacement || !engine::ReadM2BatchModelPlacement(batch, placement))
        return nullptr;
    TransparentFogFrame& frame = g_transparentFog;
    const uintptr_t* const known = frame.models + frame.objectCount;
    const uintptr_t* const found = std::find(static_cast<const uintptr_t*>(frame.models), known, placement.model);
    if (found != known)
    {
        const CachedObjectFog& object = frame.objects[found - frame.models];
        return object.fitted ? &object.fog : nullptr;
    }
    if (frame.objectCount >= kObjectFogsPerFrame)
        return nullptr;
    frame.models[frame.objectCount] = placement.model;
    CachedObjectFog& cached = frame.objects[frame.objectCount++];
    cached.fitted = PlacementMatchesCamera(placement.world, placement.cameraDistanceSquared,
                                           frame.fit.scene.in.camPos) &&
                    FitObjectFog(frame.fit, BoundsOf(placement), cached.fog);
    if (!cached.fitted)
        ++g_transparentFogStats.objectsOffCamera;
    return cached.fitted ? &cached.fog : nullptr;
}

void ApplyFogOfBatch(const void* batch, M2BatchFogArgs& args)
{
    if (const ObjectFog* fog = ObjectFogOf(batch))
    {
        ApplyObjectFog(*fog, args);
        ++g_transparentFogStats.batchesFoggedAtTheirModel;
        return;
    }
    ApplyStockFogFit(g_transparentFog.fit, args);
}

DrawnModelKind SurveyedKind(CharacterModelKind kind)
{
    switch (kind)
    {
    case CharacterModelKind::Root:
        return DrawnModelKind::OwnCharacter;
    case CharacterModelKind::Attached:
        return DrawnModelKind::AttachedToTheCharacter;
    default:
        return DrawnModelKind::Other;
    }
}

void NoteModelOfBatch(const void* batch)
{
    g_modelOfBatch = g_particleOrigins ? engine::ReadM2BatchModel(batch) : 0;
}

void SurveyDrawnBatch(const void* batch)
{
    if (!g_drawOrderSurvey.Surveying())
        return;
    engine::M2ModelPlacement placement;
    if (engine::ReadM2BatchModelPlacement(batch, placement))
        g_drawOrderSurvey.Record(placement.model, SurveyedKind(g_characterModels.KindOf(placement.model)),
                                 placement.cameraDistanceSquared);
}

void FinishDrawOrderSurvey()
{
    if (!g_drawOrderSurvey.Surveying())
        return;
    g_drawOrderSurvey.FinishFrame(g_characterModels.FocusReadable());
    ObserveM2BatchFog();
}

void OnM2BatchFog(const void* batch, M2BatchFogArgs& args)
{
    NoteModelOfBatch(batch);
    const PartClock clock(CostPart::SeeThroughFog);
    if (g_mirroring)
        return;
    SurveyDrawnBatch(batch);
    if (TransparentFogStatsCounted())
        CountM2BatchFog(args);
    if (!g_transparentFog.armed)
        return;
    ApplyFogOfBatch(batch, args);
    ++g_transparentFogStats.batchesRewritten;
}

void OnM2UnfoggedBatch(const void* batch, int& fogOn)
{
    NoteModelOfBatch(batch);
    if (g_mirroring)
        return;
    SurveyDrawnBatch(batch);
    if (TransparentFogStatsCounted())
        ++g_transparentFogStats.unfoggedBatches;
    if (!g_transparentFog.armed || !g_transparentFog.fit.fogs)
        return;
    uint16_t blendMode = 0;
    uint32_t colour = 0;
    if (!engine::ReadM2BatchBlendMode(batch, blendMode) || !UnfoggedBatchFogColour(blendMode, colour))
        return;
    M2BatchFogArgs args = {0.0f, 0.0f, kLinearStockFogExponent, &colour};
    ApplyFogOfBatch(batch, args);
    reinterpret_cast<M2FogSetterFn>(g_m2BatchFogTarget)(args.start, args.end, args.exponent, args.colour);
    fogOn = 1;
    ++g_transparentFogStats.unfoggedBatchesFogged;
}

int TransparentFogGuardFilter(unsigned code, const char* where)
{
    VF_LOG_ERROR("exception 0x%08X in %s; transparent fog disabled for this session, the fog is drawn after the world",
                 code, where);
    return EXCEPTION_EXECUTE_HANDLER;
}

void FailTransparentFog()
{
    g_transparentFogFailed = true;
    DisarmTransparentFog();
}

void FailWater();
int WaterGuardFilter(unsigned code, const char* where);

bool GroundDepthWanted()
{
    return g_drawingWorldModels && !g_failed && !g_waterFailed && !LuxvelumSwitchedOff() &&
           GlobalConfig().Get().water && WaterWantsGroundDepth(g_worldClient->device());
}

bool HidesWeatherUnderWater()
{
    return !g_failed && !LuxvelumSwitchedOff() && GlobalConfig().Get().underwaterMedium;
}

bool GodRaySourceWanted()
{
    return GlobalConfig().Get().godRays > 0.0f;
}

bool CharacterLastWanted()
{
    return g_characterLastInstalled && !g_failed && !LuxvelumSwitchedOff() && g_characterModels.FocusReadable() &&
           (GodRaySourceWanted() || g_characterLastPass.keepsGroundDepth);
}

void SetCutoutsApart(const uint32_t* indices, uint32_t count, CharacterLastList& list)
{
    const bool withoutTheCharacter = list.refusal == CharacterLastRefusal::None;
    const std::vector<OpaqueElement> remaining =
        withoutTheCharacter ? WithoutTheCharacter(g_characterLastPass.described) : g_characterLastPass.described;
    const uint32_t* const remainingIndices = withoutTheCharacter ? list.others.data() : indices;
    const uint32_t remainingCount = withoutTheCharacter ? static_cast<uint32_t>(list.others.size()) : count;
    std::vector<uint32_t> solids;
    const CharacterLastRefusal refusal =
        SplitCutoutsLast(remaining.data(), remainingIndices, remainingCount, solids, list.cutouts);
    list.cutoutsApart = refusal == CharacterLastRefusal::None;
    if (list.cutoutsApart)
        list.others = std::move(solids);
    else if (refusal != CharacterLastRefusal::NoCharacterElements)
        ++g_characterLastStats.cutoutListsLeft;
}

CharacterLastRefusal PlanCharacterLast(const void* elements, const uint32_t* indices, uint32_t count,
                                       CharacterLastList& list)
{
    const bool setsCutoutsApart = g_characterLastPass.keepsGroundDepth && g_opaqueMaterialsReadable;
    if (!DescribeOpaqueList(elements, indices, count, g_characterModels, setsCutoutsApart,
                            g_characterLastPass.described))
        return CharacterLastRefusal::UnreadableElement;
    list.refusal = CharacterLastWanted() ? SplitCharacterLast(g_characterLastPass.described.data(), indices, count,
                                                              list.others, list.character)
                                         : CharacterLastRefusal::NoCharacterElements;
    if (setsCutoutsApart)
        SetCutoutsApart(indices, count, list);
    return list.refusal;
}

CharacterLastRefusal PlanCharacterLastGuarded(const void* elements, const uint32_t* indices, uint32_t count,
                                              CharacterLastList& list)
{
    __try
    {
        return PlanCharacterLast(elements, indices, count, list);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return CharacterLastRefusal::UnreadableElement;
    }
}

void PlanOpaqueList(int list, const void* elements, const uint32_t* indices, uint32_t count)
{
    CharacterLastList& planned = g_characterLastPass.lists[list];
    planned.others.clear();
    planned.character.clear();
    planned.cutouts.clear();
    planned.cutoutsApart = false;
    planned.refusal = CharacterLastWanted() || g_characterLastPass.keepsGroundDepth
                          ? PlanCharacterLastGuarded(elements, indices, count, planned)
                          : CharacterLastRefusal::NoCharacterElements;
    if (planned.refusal == CharacterLastRefusal::UnreadableElement)
        planned.cutoutsApart = false;
    if (planned.refusal != CharacterLastRefusal::None)
        ++g_characterLastStats.refusals[static_cast<int>(planned.refusal)];
}

bool Moved(const CharacterLastList& list)
{
    return list.refusal == CharacterLastRefusal::None;
}

bool HoldsNoCharacter(const CharacterLastList& list)
{
    return Moved(list) || list.refusal == CharacterLastRefusal::NoCharacterElements;
}

void DrawPlannedOthers(OpaqueListDrawFn draw, void* state, const void* elements, const uint32_t* indices,
                       uint32_t count, const CharacterLastList& list)
{
    if (Moved(list) || list.cutoutsApart)
        draw(state, kOpaquePass, elements, list.others.data(), static_cast<uint32_t>(list.others.size()));
    else
        draw(state, kOpaquePass, elements, indices, count);
}

void NoteCharacterLast(bool wholly)
{
    CharacterLastStats& s = g_characterLastStats;
    ++(wholly ? s.wholly : s.partly);
    s.lastMoved = static_cast<unsigned>(g_characterLastPass.lists[0].character.size() +
                                        g_characterLastPass.lists[1].character.size());
    s.lastRoots = g_characterModels.Count(CharacterModelKind::Root);
    s.lastAttached = g_characterModels.Count(CharacterModelKind::Attached);
    if (s.firstMoveLogged)
        return;
    s.firstMoveLogged = true;
    VF_LOG_INFO("own character drawn last in the opaque M2 pass: %u elements of the first list and %u of the second "
                "moved after %u and %u others (%u root and %u attached models)",
                static_cast<unsigned>(g_characterLastPass.lists[0].character.size()),
                static_cast<unsigned>(g_characterLastPass.lists[1].character.size()),
                static_cast<unsigned>(g_characterLastPass.lists[0].others.size()),
                static_cast<unsigned>(g_characterLastPass.lists[1].others.size()), s.lastRoots, s.lastAttached);
}

void TakeGodRaySourceBeforeTheOwnCharacter()
{
    const char* skip = "";
    if (TakeGodRaySourceBeforeTheCharacter(g_worldClient->device(), &skip))
    {
        ++g_characterLastStats.raySourcesTaken;
        return;
    }
    ++g_characterLastStats.raySourcesSkipped;
    g_characterLastStats.lastRaySourceSkip = skip;
}

void OnTheOwnCharacterAboutToBeDrawn(bool wholly)
{
    NoteCharacterLast(wholly);
    g_drawOrderSurvey.EnterStage(DrawStage::OpaqueModelsAfterTheSplit);
    if (wholly && GodRaySourceWanted())
        TakeGodRaySourceBeforeTheOwnCharacter();
}

void DrawCutouts(OpaqueListDrawFn draw, void* state, const void* elements)
{
    unsigned drawn = 0;
    for (const CharacterLastList& list : g_characterLastPass.lists)
    {
        if (!list.cutoutsApart)
            continue;
        draw(state, kOpaquePass, elements, list.cutouts.data(), static_cast<uint32_t>(list.cutouts.size()));
        drawn += static_cast<unsigned>(list.cutouts.size());
    }
    g_characterLastStats.lastCutouts = drawn;
}

void KeepGroundDepthBeforeThePlants()
{
    __try
    {
        const bool kept = KeepWaterGroundDepth(g_worldClient->device());
        ++(kept ? g_characterLastStats.groundDepthsKept : g_characterLastStats.groundDepthsSkipped);
    }
    __except (WaterGuardFilter(GetExceptionCode(), "ground depth copy"))
    {
        FailWater();
    }
}

int MirrorGuardFilter(unsigned code)
{
    VF_LOG_ERROR("exception 0x%08X while the world was drawn mirrored; the water reflects the screen for this session",
                 code);
    return EXCEPTION_EXECUTE_HANDLER;
}

struct OpaqueList
{
    void* state;
    const void* elements;
    const uint32_t* indices;
    uint32_t count;
};

void DrawWholeOpaqueList(const void* list)
{
    const auto& opaque = *static_cast<const OpaqueList*>(list);
    reinterpret_cast<OpaqueListDrawFn>(g_opaqueListDrawTarget)(opaque.state, kOpaquePass, opaque.elements,
                                                               opaque.indices, opaque.count);
}

class MirrorDrawClock
{
public:
    MirrorDrawClock() : m_began(WaterClockSeconds()) {}
    ~MirrorDrawClock()
    {
        const double seconds = WaterClockSeconds() - m_began;
        g_mirror.drawSeconds += seconds;
        g_mirror.drawSecondsThisFrame += seconds;
    }

private:
    double m_began;
};

bool DrawModelsBehindTheMirror(FogDevice* device, const OpaqueList& list)
{
    __try
    {
        g_mirroring = 1;
        return list.count == 0 ||
               engine::DrawModelsBehindTheView(g_mirror.modelProjection, &DrawWholeOpaqueList, &list);
    }
    __finally
    {
        g_mirroring = 0;
        EndWaterMirror(device);
    }
}

void DrawModelsInTheMirror(const OpaqueList& list)
{
    FogDevice* const device = g_worldClient->device();
    if (!ContinueWaterMirror(device))
        return;
    const MirrorDrawClock clock;
    OpaqueList mirrored = list;
    if (g_mirror.clippingHooked && g_objectFogPlacement)
    {
        const std::vector<uint32_t>& models =
            ModelsInTheMirror(g_mirror.sight, list.elements, list.indices, list.count);
        mirrored.indices = models.data();
        mirrored.count = static_cast<uint32_t>(models.size());
    }
    if (!DrawModelsBehindTheMirror(device, mirrored) || g_mirror.modelsLogged)
        return;
    g_mirror.modelsLogged = true;
    VF_LOG_INFO("water mirror: the models were drawn mirrored too, %u elements in the first list", list.count);
}

void DrawModelsInTheMirrorGuarded(const OpaqueList& list)
{
    if (!g_mirror.takesModels || g_mirror.failed || !g_drawingWorldModels || !list.count)
        return;
    __try
    {
        DrawModelsInTheMirror(list);
    }
    __except (MirrorGuardFilter(GetExceptionCode()))
    {
        g_mirror.failed = true;
        g_mirror.takesModels = false;
    }
}

void LeaveOutWhatOnlyTheMirrorShows(OpaqueList& list)
{
    const std::vector<uint32_t>& models = ModelsInView(g_mirror.cameraSight, list.elements, list.indices, list.count);
    if (models.empty())
        return;
    list.indices = models.data();
    list.count = static_cast<uint32_t>(models.size());
}

void LeaveOutWhatOnlyTheMirrorShowsGuarded(OpaqueList& list)
{
    if (!g_mirror.cameraKnown || g_mirror.failed || !g_drawingWorldModels || !g_objectFogPlacement || !list.count)
        return;
    __try
    {
        LeaveOutWhatOnlyTheMirrorShows(list);
    }
    __except (MirrorGuardFilter(GetExceptionCode()))
    {
        g_mirror.failed = true;
        g_mirror.cameraKnown = false;
    }
}

void DrawOpaqueList(void* state, uint32_t pass, const void* elements, const uint32_t* indices, uint32_t count,
                    int list)
{
    const auto draw = reinterpret_cast<OpaqueListDrawFn>(g_opaqueListDrawTarget);
    if (pass != kOpaquePass)
    {
        draw(state, pass, elements, indices, count);
        return;
    }
    OpaqueList seen = {state, elements, indices, count};
    DrawModelsInTheMirrorGuarded(seen);
    LeaveOutWhatOnlyTheMirrorShowsGuarded(seen);
    indices = seen.indices;
    count = seen.count;
    if (list == 0)
    {
        const PartClock clock(CostPart::ModelOrder);
        ++g_characterLastStats.passes;
        RefreshCharacterModels();
        g_characterLastPass.keepsGroundDepth = GroundDepthWanted();
    }
    {
        const PartClock clock(CostPart::ModelOrder);
        PlanOpaqueList(list, elements, indices, count);
    }
    DrawPlannedOthers(draw, state, elements, indices, count, g_characterLastPass.lists[list]);
    if (list == 0)
        return;
    if (g_characterLastPass.keepsGroundDepth)
    {
        KeepGroundDepthBeforeThePlants();
        DrawCutouts(draw, state, elements);
    }
    const CharacterLastList& first = g_characterLastPass.lists[0];
    const CharacterLastList& second = g_characterLastPass.lists[1];
    if (!Moved(first) && !Moved(second))
        return;
    OnTheOwnCharacterAboutToBeDrawn(HoldsNoCharacter(first) && HoldsNoCharacter(second));
    if (Moved(first))
        draw(state, kOpaquePass, elements, first.character.data(), static_cast<uint32_t>(first.character.size()));
    if (Moved(second))
        draw(state, kOpaquePass, elements, second.character.data(), static_cast<uint32_t>(second.character.size()));
}

constexpr DWORD kWeatherLogIntervalMs = 60000;

struct WeatherState
{
    WeatherEffects effects;
    WalkerFrame walkers;
    FrameInputs in = {};
    WaterInputs sky = {};
    bool hooked = false;
    bool failed = false;
    bool frameReady = false;
    DWORD lastLog = 0;
};

WeatherState g_weather;

bool WeatherEffectsRun()
{
    return g_weather.hooked && !g_weather.failed && !g_failed && !LuxvelumSwitchedOff();
}

LONG WeatherGuardFilter(DWORD code, const char* where)
{
    VF_LOG_ERROR("exception 0x%08lX in the %s; wet ground and lightning are off", code, where);
    return EXCEPTION_EXECUTE_HANDLER;
}

void AdvanceTheWeather()
{
    const PartClock clock(CostPart::Weather);
    float camera[3];
    engine::ReadMirrorCamera(camera);
    g_weather.effects.Advance(WaterClockSeconds(), engine::CurrentMapId(), camera, engine::CurrentRainIntensity(),
                              engine::CurrentWeather(), GlobalConfig().Get(), &engine::HighestSurface);
    if (g_weather.effects.HasPuddles(GlobalConfig().Get()) && engine::CaptureWalkers(camera, g_weather.walkers))
        g_weather.effects.Walk(g_weather.walkers);
}

void OnWeatherUpdated()
{
    if (!WeatherEffectsRun())
        return;
    __try
    {
        AdvanceTheWeather();
    }
    __except (WeatherGuardFilter(GetExceptionCode(), "weather update"))
    {
        g_weather.failed = true;
    }
}

bool FootInPuddle(const float* foot)
{
    if (!WeatherEffectsRun() || !g_weather.effects.HasPuddles(GlobalConfig().Get()))
        return false;
    __try
    {
        return g_weather.effects.PuddleUnder(foot) >= kShallowestPuddle;
    }
    __except (WeatherGuardFilter(GetExceptionCode(), "puddle under a foot"))
    {
        g_weather.failed = true;
        return false;
    }
}

void OnFootfall(uint64_t guid, const float* foot, bool sprayed)
{
    if (!WeatherEffectsRun() || !g_weather.effects.HasPuddles(GlobalConfig().Get()))
        return;
    __try
    {
        g_weather.effects.Footfall(guid, foot, sprayed);
    }
    __except (WeatherGuardFilter(GetExceptionCode(), "footfall"))
    {
        g_weather.failed = true;
    }
}

void LogTheWeather(FogDevice* device)
{
    const DWORD now = GetTickCount();
    if (now - g_weather.lastLog < kWeatherLogIntervalMs)
        return;
    g_weather.lastLog = now;
    const WeatherEffectsStats s = g_weather.effects.TakeStats();
    const double frames = std::max(s.frames, 1u);
    char gpu[224];
    DescribeWeatherGpuTimes(device, gpu, sizeof(gpu));
    VF_LOG_INFO("weather %u: rain %.2f, ground %.2f wet, roofs known %.0f%%; %u frames, ground drawn wet in %u, "
                "splashes in %u, %u steps in puddles (%u footfalls of the client, %u with its spray), "
                "%u lightning strikes; %.1f heights a frame in %.2f ms; %s",
                g_weather.effects.Weather(), g_weather.effects.Intensity(), g_weather.effects.Wetness(),
                100.0f * g_weather.effects.Shelter().KnownShare(), s.frames, s.wetFrames, s.splashFrames,
                g_weather.effects.Steps().Count(), s.wetFootfalls, s.sprays, s.strikes,
                s.queries / frames, 1000.0 * s.querySeconds / frames, gpu);
}

void WetTheGround(FogDevice* device)
{
    const Config& cfg = GlobalConfig().Get();
    const bool wet = g_weather.effects.WetsTheGround(cfg);
    const bool active = wet || g_weather.effects.Flashes(cfg);
    g_weather.frameReady = active && engine::WorldSeenFromOutdoors() && GameWaterFrameInputs(g_weather.in) &&
                           GameWaterInputs(g_weather.sky);
    if (!active)
        return;
    LogTheWeather(device);
    if (wet && g_weather.frameReady && !g_weather.in.inLiquid &&
        DrawWetGround(device, g_weather.in, g_weather.sky, g_weather.effects, cfg))
        g_weather.effects.CountWet();
}

void WetTheGroundGuarded(FogDevice* device)
{
    g_weather.frameReady = false;
    if (!WeatherEffectsRun())
        return;
    __try
    {
        WetTheGround(device);
    }
    __except (WeatherGuardFilter(GetExceptionCode(), "wet ground"))
    {
        g_weather.failed = true;
    }
}

void RememberTheWorldForPuddles()
{
    if (!WeatherEffectsRun() || !g_weather.frameReady || g_weather.in.inLiquid)
        return;
    g_weather.frameReady = false;
    __try
    {
        RememberForPuddles(g_worldClient->device(), g_weather.in, g_weather.effects, GlobalConfig().Get());
    }
    __except (WeatherGuardFilter(GetExceptionCode(), "what the puddles remember"))
    {
        g_weather.failed = true;
    }
}

void OnWeatherDrawn()
{
    if (!WeatherEffectsRun() || !g_weather.frameReady || g_weather.in.inLiquid)
        return;
    __try
    {
        if (g_weather.effects.Splashes(GlobalConfig().Get()) &&
            DrawPuddleSplashes(g_worldClient->device(), g_weather.in, g_weather.effects, GlobalConfig().Get()))
            g_weather.effects.CountSplashes();
        if (g_weather.effects.Flashes(GlobalConfig().Get()))
            DrawLightningStrike(g_worldClient->device(), g_weather.in, g_weather.effects, GlobalConfig().Get());
    }
    __except (WeatherGuardFilter(GetExceptionCode(), "splashes and lightning"))
    {
        g_weather.failed = true;
    }
}

void OnOpaqueDone()
{
    g_drawOrderSurvey.EnterStage(DrawStage::BeforeTheLiquid);
    FogDevice* device = g_worldClient->device();
    if (!device)
        return;
    g_worldClient->captureOpaqueState(RealDevice(device));
    WetTheGroundGuarded(device);
}

void DrawFogBeforeWorldText()
{
    if (g_failed || LuxvelumSwitchedOff() || !g_transparentFog.inWorld || g_transparentFog.composited ||
        g_transparentFog.drawnBeforeWorldText)
        return;
    ForeverLookBeforeEarlyFog();
    g_transparentFog.drawnBeforeWorldText = RenderCurrentWorldFog(g_worldClient->device());
}

void DrawFogAtWorldDone()
{
    if (g_failed || LuxvelumSwitchedOff())
        return;
    if (g_transparentFog.composited)
        RenderGodRaysOverTheWorld(g_worldClient->device());
    else if (!g_transparentFog.drawnBeforeWorldText)
        RenderCurrentWorldFog(g_worldClient->device());
}

void OnWorldDone()
{
    const PartClock clock(CostPart::FogPasses);
    FinishDrawOrderSurvey();
    DrawFogAtWorldDone();
    RememberTheWorldForPuddles();
    DisarmTransparentFog();
    g_worldClient->endWorld();
}

int GuardFilter(unsigned code, const char* where)
{
    VF_LOG_ERROR("exception 0x%08X in %s; fog disabled for this session", code, where);
    return EXCEPTION_EXECUTE_HANDLER;
}

void RecordWaterSkip(const char* reason)
{
    g_waterStatus = {false, reason};
    const StatusLogLine line = g_waterLog.Skip(reason);
    if (line.write)
        LogWrite(line.level, "water skipped: %s", reason);
}

void RecordWaterIdle(const char* state)
{
    g_waterStatus = {false, state};
    const StatusLogLine line = g_waterLog.Idle(state);
    if (line.write)
        LogWrite(line.level, "water idle: %s%s", state,
                 line.level == LogLevel::Info ? " (repeats are logged at LogLevel 2)" : "");
}

unsigned WaterClassBit(WaterClass waterClass)
{
    return 1u << static_cast<unsigned>(waterClass);
}

const char* DrawnWaterClassesText(unsigned classMask, bool flatWaves)
{
    const unsigned key = classMask | (flatWaves ? kFlatWavesBit : 0u);
    if (key == g_drawnWaterClassesTextMask)
        return g_drawnWaterClassesText;
    g_drawnWaterClassesTextMask = key;
    g_drawnWaterClassesText[0] = 0;
    for (WaterClass waterClass : {WaterClass::Lake, WaterClass::River, WaterClass::Ocean, WaterClass::Interior})
    {
        if (!(classMask & WaterClassBit(waterClass)))
            continue;
        const size_t used = std::strlen(g_drawnWaterClassesText);
        std::snprintf(g_drawnWaterClassesText + used, sizeof(g_drawnWaterClassesText) - used, "%s%s",
                      used ? ", " : "", WaterClassLabel(waterClass));
    }
    if (flatWaves)
    {
        const size_t used = std::strlen(g_drawnWaterClassesText);
        std::snprintf(g_drawnWaterClassesText + used, sizeof(g_drawnWaterClassesText) - used, "; flat waves");
    }
    return g_drawnWaterClassesText;
}

void RecordWaterDrawn(unsigned classMask, bool flatWaves)
{
    g_waterStatus = {true, DrawnWaterClassesText(classMask, flatWaves)};
    g_waterLog.Drawn();
}

enum class WaterArming
{
    Armed,
    Idle,
    Failed,
};

WaterArming ArmWaterPass(FogDevice* device, const Config& cfg, const char** reason)
{
    FrameInputs in = {};
    if (!g_waterClient->frameInputs(in))
    {
        *reason = "invalid frame inputs";
        return WaterArming::Failed;
    }
    if (in.inLiquid)
    {
        g_classifyingUnderWater = true;
        *reason = "camera under water";
        return WaterArming::Idle;
    }
    WaterInputs water = {};
    if (!g_waterClient->waterInputs(water))
    {
        *reason = "the client's water colours are unavailable";
        return WaterArming::Failed;
    }
    water.contacts = {};
    if (cfg.waterRipples > 0.0f)
        g_waterClient->contacts(in, water.contacts);
    water.ships = {};
    g_waterClient->ships(in, water.ships);
    const char* skip = "";
    if (BeginWaterPass(device, in, water, cfg, &skip))
        return WaterArming::Armed;
    *reason = skip && *skip ? skip : "the water pass could not start";
    return WaterArming::Failed;
}

void OnWaterPassBegin(const void* liquidRenderer)
{
    const PartClock clock(CostPart::WaterPasses);
    g_waterPassRanThisFrame = true;
    g_waterPassDevice = nullptr;
    g_waterClassesThisPass = 0;
    g_classifyingUnderWater = false;
    std::fill(std::begin(g_underwaterDraws), std::end(g_underwaterDraws), 0u);
    const Config& cfg = GlobalConfig().Get();
    if (g_waterFailed || !cfg.water || LuxvelumSwitchedOff())
        return;
    if (g_failed)
    {
        RecordWaterSkip("the fog stopped after an exception");
        return;
    }
    if (!engine::TransparentLiquidsQueued(liquidRenderer))
    {
        RecordWaterIdle("no water in view");
        return;
    }
    FogDevice* device = g_waterClient->device();
    if (!device)
    {
        RecordWaterSkip("no fog device");
        return;
    }
    const char* reason = "the water pass could not start";
    g_waterPassDevice = device;
    g_waterResourcesDevice = device;
    const WaterArming arming = ArmWaterPass(device, cfg, &reason);
    if (arming == WaterArming::Armed)
        return;
    g_waterPassDevice = nullptr;
    if (arming == WaterArming::Idle)
        RecordWaterIdle(reason);
    else
        RecordWaterSkip(reason);
}

void OnWaterPassEnd()
{
    const PartClock clock(CostPart::WaterPasses);
    if (!g_waterPassDevice)
        return;
    const WaterPassEnd end = EndWaterPass(g_waterPassDevice);
    g_waterPassDevice = nullptr;
    g_waterShadedThisFrame = g_waterShadedThisFrame || end.shaded;
    if (end.shaded)
    {
        g_waterRipplesAvailable = end.ripplesAvailable;
        RecordWaterDrawn(end.shadedClasses, end.flatWaves);
    }
    else if (!g_waterClassesThisPass)
        RecordWaterIdle("no water in view");
    else
        RecordWaterSkip(end.skipReason && *end.skipReason ? end.skipReason : "the water pass shaded nothing");
}

void TagWaterDrawUnsafe(const void* liquidSettings)
{
    const WaterClass waterClass = g_waterClient->classify(liquidSettings);
    TagWaterDraw(g_waterPassDevice, waterClass);
    if (waterClass != WaterClass::None)
        g_waterClassesThisPass |= WaterClassBit(waterClass);
}

void NoteBuildingInView(const float* box)
{
    if (g_mirror.buildings.size() >= kMostWatersInView)
        return;
    WaterBox building;
    std::copy_n(box, std::size(building.box), building.box);
    g_mirror.buildings.push_back(building);
}

void TellOfBuildingsAtTheWater()
{
    FogDevice* const device = g_worldClient->device();
    float camera[3];
    engine::ReadMirrorCamera(camera);
    const float reach = BuildingsToldAtTheWater(device) ? kBuildingLeavesTheWaterYards : kBuildingAtTheWaterYards;
    TellWaterOfBuildings(device, BuildingAtTheWater(g_mirror.buildings, g_mirror.waters, camera, reach));
    g_mirror.buildings.clear();
}

void NoteWaterInView(const float* box)
{
    float camera[3];
    engine::ReadMirrorCamera(camera);
    g_mirror.picker.Add(box, camera);
    if (g_mirror.waters.size() >= kMostWatersInView)
        return;
    WaterBox water;
    std::copy_n(box, std::size(water.box), water.box);
    g_mirror.waters.push_back(water);
}

void NoteWaterInABuilding(const void* liquidSettings, const void* geometry, const float* world, const float* bounds)
{
    __try
    {
        float box[6];
        if (g_waterClient->classify(liquidSettings) != WaterClass::None &&
            engine::ReadBuildingWater(geometry, world, bounds, box))
            NoteWaterInView(box);
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water height reading"))
    {
        g_mirror.failed = true;
    }
}

void CountUnderwaterDrawUnsafe(const void* liquidSettings)
{
    const int index = static_cast<int>(g_waterClient->classify(liquidSettings));
    if (index <= 0 || index >= kWaterClassCount)
        return;
    ++g_underwaterDraws[index];
    const unsigned* most = std::max_element(std::begin(g_underwaterDraws), std::end(g_underwaterDraws));
    g_underwaterClass = static_cast<WaterClass>(most - std::begin(g_underwaterDraws));
}

void AbortArmedWaterPass()
{
    FogDevice* device = g_waterPassDevice;
    g_waterPassDevice = nullptr;
    if (device)
        AbortWaterPass(device);
}

void ReleaseWaterWhenOff()
{
    if (!g_waterResourcesDevice || (!g_waterFailed && GlobalConfig().Get().water && !LuxvelumSwitchedOff()))
        return;
    FogDevice* device = g_waterResourcesDevice;
    g_waterResourcesDevice = nullptr;
    if (device == g_waterClient->device())
        ReleaseWaterResources(device);
}

bool RingsReplaceClientSprites(const Config& cfg)
{
    return !g_waterFailed && cfg.water && !LuxvelumSwitchedOff() && cfg.waterRipples > 0.0f &&
           !cfg.waterClientSplashes && g_waterRipplesAvailable && g_waterClient->contactsSupported();
}

void UpdateClientRippleSprites()
{
    const bool allowed = RingsReplaceClientSprites(GlobalConfig().Get());
    GlobalClientRippleSprites().Update(allowed, g_waterShadedThisFrame, WaterClockSeconds());
    g_waterShadedThisFrame = false;
}

void PickTheMirrorPlane()
{
    g_mirror.planeKnown = g_mirror.picker.Pick(g_mirror.planeHeight);
    g_mirror.planePicked = true;
}

void PickTheMirrorPlaneWithoutTerrain()
{
    if (!g_mirror.planePicked)
    {
        PickTheMirrorPlane();
        if (g_mirror.cullingHooked)
            TellOfBuildingsAtTheWater();
        g_mirror.waters.clear();
    }
    g_mirror.planePicked = false;
}

bool WantsTheMirror(const Config& cfg)
{
    return g_mirror.hooked && !g_mirror.failed && g_mirror.planeKnown && !g_waterFailed && !g_failed &&
           cfg.water && cfg.waterMirror > 0.0f && cfg.waterReflections > 0.0f && cfg.waterQuality > 1 &&
           !LuxvelumSwitchedOff();
}

void LogMirroredDraws()
{
    const MirrorClippingStats s = TakeMirrorClippingStats();
    const double frames = std::max(g_mirror.framesDrawn, 1u);
    VF_LOG_INFO("  drawn mirrored a frame, of those the client holds: %.1f of %.1f building parts, %.1f of %.1f "
                "batches of the parts drawn, %.1f of %.1f pieces of ground, %.1f of %.1f model elements; %.2f ms of "
                "the processor",
                s.groupsDrawn / frames, s.groups / frames, s.batchesDrawn / frames, s.batches / frames,
                s.chunksDrawn / frames, s.chunks / frames, s.modelsDrawn / frames, s.models / frames,
                1000.0 * g_mirror.drawSeconds / frames);
    const double framesKept = std::max(g_mirror.framesKept, 1u);
    VF_LOG_INFO("  drawn in the mirror alone: %.1f pieces of ground, %.1f model elements; fog hides what is farther "
                "than %.0f yd at the water and %.0f yd on a hill of %.0f yd",
                s.chunksOnlyMirrored / framesKept, s.modelsOnlyMirrored / framesKept,
                std::min(g_mirror.sight.Reach().veil.HidesFrom(g_mirror.planeHeight), kFarthestLoggedYards),
                std::min(g_mirror.sight.Reach().veil.HidesFrom(g_mirror.planeHeight + kLoggedHillYards),
                         kFarthestLoggedYards),
                kLoggedHillYards);
    g_mirror.drawSeconds = 0.0;
}

void LogKeptForTheMirror()
{
    const DWORD now = GetTickCount();
    ++g_mirror.framesKept;
    if (now - g_mirror.keptLogTicks < kMirrorKeptLogIntervalMs)
        return;
    g_mirror.keptLogTicks = now;
    const unsigned kept = TakeKeptForTheMirror();
    VF_LOG_INFO("water mirror: drawn in %u of %u frames with water; %.1f things a frame kept for the water though "
                "the camera does not see them",
                g_mirror.framesDrawn, g_mirror.framesWithWater, static_cast<double>(kept) / g_mirror.framesKept);
    LogMirroredDraws();
    g_mirror.framesKept = 0;
    g_mirror.framesDrawn = 0;
    g_mirror.framesWithWater = 0;
}

void KeepTheMirroredWorldVisible(FogDevice* device)
{
    const PartClock clock(CostPart::MirrorSetup);
    const bool waterSeen = g_mirror.cullingHooked && WaterWantsMirror(device);
    const bool keep = waterSeen && WantsTheMirror(GlobalConfig().Get());
    ReflectedReach reach = g_mirror.sight.Reach();
    reach.waterHeight = g_mirror.planeHeight;
    if (keep)
        engine::ReadMirrorCamera(reach.camera);
    KeepWhatTheWaterReflects(keep, reach);
    g_mirror.keepsMore = keep;
    g_mirror.cameraKnown = false;
    if (waterSeen)
        LogKeptForTheMirror();
}

void DrawTheMirrorOn(FogDevice* device, const MirrorView& view)
{
    if (!BeginWaterMirror(device, view))
        return;
    bool drawn = false;
    __try
    {
        g_mirroring = 1;
        if (g_mirror.clippingHooked)
            ClipToTheMirror(g_mirror.sight);
        drawn = engine::DrawTheWorldThrough(view);
    }
    __finally
    {
        StopClipping();
        g_mirroring = 0;
        EndWaterMirror(device);
    }
    g_mirror.takesModels = drawn;
    g_mirror.framesDrawn += drawn ? 1 : 0;
    if (!drawn || g_mirror.logged)
        return;
    g_mirror.logged = true;
    VF_LOG_INFO("water mirror: the world was drawn mirrored in the water at %.2f yd", view.planeHeight);
}

void DrawTheMirror()
{
    g_mirror.takesModels = false;
    PickTheMirrorPlane();
    if (g_mirror.cullingHooked)
        TellOfBuildingsAtTheWater();
    std::vector<WaterBox> waters;
    waters.swap(g_mirror.waters);
    g_mirror.waters.reserve(waters.size());
    if (WaterWantsMirror(g_waterClient->device()))
        ++g_mirror.framesWithWater;
    if (!WantsTheMirror(GlobalConfig().Get()) || !engine::WorldSeenFromOutdoors())
        return;
    engine::MirrorClient client;
    MirrorView view;
    if (engine::ReadMirrorClient(client) &&
        MirrorTheCamera(client.cameraRelativeView, client.d3dProjection, client.camera[2], g_mirror.planeHeight,
                        view) &&
        MirrorBehindTheView(client.cameraRelativeView, view, g_mirror.modelProjection))
    {
        const MirrorDrawClock clock;
        g_mirror.sight.Look(view, client.camera, WindowOfTheWater(view, client.camera, waters),
                            VeilOverTheWater(g_waterClient->device()));
        DrawTheMirrorOn(g_waterClient->device(), view);
    }
}

void LookThroughTheCamera()
{
    engine::MirrorClient client;
    g_mirror.cameraKnown = g_mirror.keepsMore && g_mirror.clippingHooked && !g_mirror.failed &&
                           engine::WorldSeenFromOutdoors() && engine::ReadMirrorClient(client);
    if (!g_mirror.cameraKnown)
        return;
    g_mirror.cameraSight.LookThroughTheCamera(client.cameraRelativeView, client.d3dProjection, client.camera);
    ClipGroundToTheCamera(g_mirror.cameraSight);
}

void EndWaterFrame()
{
    if (!g_waterHooksInstalled)
        return;
    PickTheMirrorPlaneWithoutTerrain();
    if (g_waterPassDevice)
    {
        AbortArmedWaterPass();
        RecordWaterSkip("the water pass did not finish");
    }
    else if (!g_waterPassRanThisFrame)
        RecordWaterIdle("no liquid pass in this frame");
    g_waterPassRanThisFrame = false;
    UpdateClientRippleSprites();
    ReleaseWaterWhenOff();
}

int WaterGuardFilter(unsigned code, const char* where)
{
    if (!g_waterFaultLogged)
        VF_LOG_ERROR("exception 0x%08X in %s; water disabled for this session, the fog continues", code, where);
    g_waterFaultLogged = true;
    return EXCEPTION_EXECUTE_HANDLER;
}

void FailWater()
{
    g_waterFailed = true;
    GlobalClientRippleSprites().Restore();
    __try
    {
        AbortArmedWaterPass();
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water pass abort"))
    {
        g_waterPassDevice = nullptr;
    }
}

void CountUnderwaterDraw(const void* liquidSettings)
{
    __try
    {
        CountUnderwaterDrawUnsafe(liquidSettings);
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water classification under water"))
    {
        FailWater();
    }
}

bool TagArmedWaterDraw(const void* liquidSettings)
{
    if (!g_waterPassDevice)
    {
        if (g_classifyingUnderWater)
            CountUnderwaterDraw(liquidSettings);
        return false;
    }
    __try
    {
        TagWaterDrawUnsafe(liquidSettings);
        return true;
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water draw classification"))
    {
        FailWater();
        return false;
    }
}

void UntagArmedWaterDraw()
{
    if (!g_waterPassDevice)
        return;
    __try
    {
        UntagWaterDraw(g_waterPassDevice);
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water draw untag"))
    {
        FailWater();
    }
}

void EndWaterFrameGuarded()
{
    __try
    {
        EndWaterFrame();
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water frame end"))
    {
        FailWater();
    }
}

bool PatchCallSite(uintptr_t site, uintptr_t expectedTarget, const void* thunk)
{
    auto* bytes = reinterpret_cast<unsigned char*>(site);
    int32_t rel;
    std::memcpy(&rel, bytes + 1, sizeof(rel));
    if (bytes[0] != kCallRel32Opcode || site + kCallRel32Size + rel != expectedTarget)
    {
        VF_LOG_ERROR("call site 0x%08X does not match (E8 -> 0x%08X expected); hooks not installed",
                     static_cast<unsigned>(site), static_cast<unsigned>(expectedTarget));
        return false;
    }
    int32_t newRel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(thunk) - (site + kCallRel32Size));
    DWORD old;
    if (!VirtualProtect(bytes + 1, sizeof(newRel), PAGE_EXECUTE_READWRITE, &old))
        return false;
    std::memcpy(bytes + 1, &newRel, sizeof(newRel));
    VirtualProtect(bytes + 1, sizeof(newRel), old, &old);
    FlushInstructionCache(GetCurrentProcess(), bytes, kCallRel32Size);
    return true;
}

bool SiteMatches(uintptr_t site, uintptr_t expectedTarget)
{
    auto* bytes = reinterpret_cast<const unsigned char*>(site);
    int32_t rel;
    std::memcpy(&rel, bytes + 1, sizeof(rel));
    return bytes[0] == kCallRel32Opcode && site + kCallRel32Size + rel == expectedTarget;
}

float g_loggedFarClip = -1.0f;
int g_loggedFarClipMap = -1;

float ClientFarClipClamp(float farClipSetting, int mapId)
{
    return reinterpret_cast<engine::FarClipClampFn>(engine::kFarClipClamp)(farClipSetting, mapId);
}

bool IsContinentCappedByExtensionsDll(int mapId)
{
    return mapId == kEasternKingdomsMap || mapId == kKalimdorMap || mapId == kOutlandMap || mapId == kNorthrendMap;
}

const Config& ReloadedConfig()
{
    GlobalConfig().ReloadIfChanged();
    return GlobalConfig().Get();
}

float LiftedFarClipClamp(float farClipSetting, int mapId)
{
    float result = ClientFarClipClamp(farClipSetting, mapId);
    const float farClipMax = ReloadedConfig().farClipMax;
    if (farClipMax > 0.0f && IsContinentCappedByExtensionsDll(mapId) && std::isfinite(farClipSetting))
        result = std::max(result,
                          std::clamp(farClipSetting, kEngineFarClipMin, std::min(farClipMax, kEngineFarClipMax)));
    if (result != g_loggedFarClip || mapId != g_loggedFarClipMap)
    {
        g_loggedFarClip = result;
        g_loggedFarClipMap = mapId;
        VF_LOG_INFO("far clip: map %d, farclip setting %.1f -> %.2f", mapId, farClipSetting, result);
    }
    return result;
}
}

extern "C" float __cdecl vf_far_clip_clamp(float farClipSetting, int mapId)
{
    __try
    {
        return LiftedFarClipClamp(farClipSetting, mapId);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return ClientFarClipClamp(farClipSetting, mapId);
    }
}

void LogCosts(const GpuTime (&gpu)[kCostStages], const float (&gpuParts)[kGpuParts])
{
    const CostProbe& probe = GlobalCostProbe();
    const CostFrame whole = probe.Median(0);
    VF_LOG_INFO("cost measurement, medians a frame:");
    for (int stage = 0; stage < kCostStages; ++stage)
    {
        const CostFrame m = probe.Median(stage);
        VF_LOG_INFO("  %s: %.2f ms (%.1f FPS, %+.2f ms), gpu %.2f ms (%+.2f ms), world %.2f ms, mirror %.2f ms, "
                    "Present %.2f ms, %.0f draws, %.0f of them mirrored (%u frames)",
                    kCostStage[stage].name, 1000.0 * m.frame, m.frame > 0.0 ? 1.0 / m.frame : 0.0,
                    1000.0 * (m.frame - whole.frame), gpu[stage].medianMs, gpu[stage].medianMs - gpu[0].medianMs,
                    1000.0 * m.world, 1000.0 * m.mirror, 1000.0 * m.present, m.draws, m.mirroredDraws,
                    probe.Frames(stage));
    }
    VF_LOG_INFO("  of the processor's time with everything on:");
    for (int part = 0; part < kCostParts; ++part)
        VF_LOG_INFO("    %s %.3f ms", CostPartName(static_cast<CostPart>(part)),
                    1000.0 * SecondsOfPart(static_cast<CostPart>(part)) / std::max(probe.Frames(0), 1u));
    VF_LOG_INFO("  of the graphics card's time with everything on:");
    for (int part = 0; part < kGpuParts; ++part)
        VF_LOG_INFO("    %s %.2f ms", GpuPartName(static_cast<GpuPart>(part)), gpuParts[part]);
}

void UseCostStage()
{
    const CostProbe& probe = GlobalCostProbe();
    HoldLuxvelumOff(probe.Running() && kCostStage[probe.Stage()].switchedOff);
    if (probe.Running())
        GlobalConfig().Measure(kCostStage[probe.Stage()].change);
    else
        GlobalConfig().StopMeasuring();
}

void TakeGpuParts(float (&medians)[kGpuParts])
{
    for (int part = 0; part < kGpuParts; ++part)
        medians[part] = TakeMedianOfGpuPart(static_cast<GpuPart>(part));
}

void MeasureCosts(double now, const CostFrame& frame)
{
    static GpuTime gpu[kCostStages];
    static float gpuParts[kGpuParts];
    CostProbe& probe = GlobalCostProbe();
    const int stage = probe.Stage();
    FogDevice* const device = g_worldClient->device();
    switch (probe.Advance(now, frame))
    {
    case CostStep::Idle:
        return;
    case CostStep::MeasuringBegins:
        TakeFrameGpuTime(device);
        if (stage == 0)
        {
            ForgetParts();
            TakeGpuParts(gpuParts);
        }
        break;
    case CostStep::StageEnds:
        gpu[stage] = TakeFrameGpuTime(device);
        if (stage == 0)
            TakeGpuParts(gpuParts);
        if (probe.Finished())
        {
            LogCosts(gpu, gpuParts);
            ReleaseGpuParts();
        }
        break;
    default:
        break;
    }
    UseCostStage();
    TimeTheFrameOnTheGpu(device, probe.Running());
    TimeTheGpuParts(probe.Running() && probe.Stage() == 0);
}

struct FrameClock
{
    double began = -1.0;
    double worldSeconds = 0.0;
};

FrameClock g_frameClock;

void MeasureTheFrameBefore()
{
    const double now = WaterClockSeconds();
    const FrameWork work = GlobalFrameWork();
    GlobalFrameWork() = {};
    const double mirrorSeconds = g_mirror.drawSecondsThisFrame;
    g_mirror.drawSecondsThisFrame = 0.0;
    const double frameSeconds = now - g_frameClock.began;
    const bool measured = g_frameClock.began >= 0.0;
    g_frameClock.began = now;
    if (!measured)
        return;
    MeasureCosts(now, {frameSeconds, g_frameClock.worldSeconds, mirrorSeconds, work.presentSeconds,
                       static_cast<double>(work.draws), static_cast<double>(work.mirroredDraws)});
}

extern "C" void __cdecl vf_on_frame_begin()
{
    MeasureTheFrameBefore();
    __try
    {
        FollowLuxvelumSwitch();
        OnFrameBegin();
    }
    __except (GuardFilter(GetExceptionCode(), "frame begin hook"))
    {
        g_failed = true;
    }
}

extern "C" void __cdecl vf_on_frame_end()
{
    g_frameClock.worldSeconds = WaterClockSeconds() - g_frameClock.began;
    EndWaterFrameGuarded();
    __try
    {
        OnFrameEnd();
    }
    __except (GuardFilter(GetExceptionCode(), "frame end hook"))
    {
        g_failed = true;
    }
    ForeverLookAtFrameEnd();
}

extern "C" void __cdecl vf_on_water_pass_begin(const void* liquidRenderer)
{
    __try
    {
        OnWaterPassBegin(liquidRenderer);
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water pass begin hook"))
    {
        FailWater();
    }
    if (g_waterPassBeginReusesArgumentSlot)
        *static_cast<const void* volatile*>(&liquidRenderer) = nullptr;
}

extern "C" void __cdecl vf_on_water_pass_end()
{
    __try
    {
        OnWaterPassEnd();
    }
    __except (WaterGuardFilter(GetExceptionCode(), "water pass end hook"))
    {
        FailWater();
    }
}

extern "C" void __cdecl vf_on_liquid_begin()
{
    __try
    {
        OnLiquidSurfaceBegin();
    }
    __except (GuardFilter(GetExceptionCode(), "liquid begin hook"))
    {
        g_failed = true;
    }
}

extern "C" void __cdecl vf_on_liquid_end()
{
    __try
    {
        OnLiquidSurfaceEnd();
    }
    __except (GuardFilter(GetExceptionCode(), "liquid end hook"))
    {
        g_failed = true;
    }
}

extern "C" void __cdecl vf_on_transparents_begin()
{
    __try
    {
        OnTransparentsBegin();
    }
    __except (GuardFilter(GetExceptionCode(), "transparent fog hook"))
    {
        g_failed = true;
        DisarmTransparentFog();
    }
}

extern "C" void __cdecl vf_on_m2_batch_fog(const void* batch, M2BatchFogArgs* args)
{
    __try
    {
        OnM2BatchFog(batch, *args);
    }
    __except (TransparentFogGuardFilter(GetExceptionCode(), "M2 batch fog hook"))
    {
        FailTransparentFog();
    }
}

extern "C" void __cdecl vf_on_m2_unfogged_batch(const void* batch, int* fogOn)
{
    __try
    {
        OnM2UnfoggedBatch(batch, *fogOn);
    }
    __except (TransparentFogGuardFilter(GetExceptionCode(), "unfogged M2 batch hook"))
    {
        FailTransparentFog();
    }
}

extern "C" void __cdecl vf_draw_opaque_list(void* state, uint32_t pass, const void* elements,
                                            const uint32_t* indices, uint32_t count, int list)
{
    DrawOpaqueList(state, pass, elements, indices, count, list);
}

int TerrainLightGuardFilter(unsigned code)
{
    VF_LOG_ERROR("exception 0x%08X in the terrain light hook; the ground keeps the client's torch light", code);
    return EXCEPTION_EXECUTE_HANDLER;
}

using TerrainShaderFn = void(__cdecl*)(uintptr_t renderChunk, int layers, int specular);

static void __cdecl TerrainShaderThunk(uintptr_t renderChunk, int layers, int specular)
{
    reinterpret_cast<TerrainShaderFn>(engine::kTerrainShaderTarget)(renderChunk, layers, specular);
    if (g_mirroring)
        return;
    __try
    {
        FollowClientShadows();
        LightTerrainChunk(renderChunk);
    }
    __except (TerrainLightGuardFilter(GetExceptionCode()))
    {
        g_terrainLights.failed = true;
        g_terrainLights.lit = false;
        ClearTerrainChunkLights();
        StopAwaitingWorldShadows();
    }
}

static void __cdecl TerrainPassThunk()
{
    __try
    {
        DrawTheMirror();
        LookThroughTheCamera();
    }
    __except (MirrorGuardFilter(GetExceptionCode()))
    {
        g_mirror.failed = true;
        g_mirror.cameraKnown = false;
    }
    reinterpret_cast<void(__cdecl*)()>(engine::kTerrainPassTarget)();
    StopClipping();
}

static int __cdecl MapObjectBatchCullThunk(const float* box)
{
    if (g_mirroring)
        return HiddenFromTheMirror(box) ? 1 : 0;
    return reinterpret_cast<int(__cdecl*)(const float*)>(engine::kMapObjectBatchCullTarget)(box);
}

extern "C" void __cdecl vf_on_opaque_begin()
{
    ClearTerrainChunkLights();
    StopAwaitingWorldShadows();
    g_drawingWorldModels = true;
}

extern "C" void __cdecl vf_on_opaque_done()
{
    g_drawingWorldModels = false;
    __try
    {
        OnOpaqueDone();
    }
    __except (GuardFilter(GetExceptionCode(), "opaque hook"))
    {
        g_failed = true;
    }
}

extern "C" void __cdecl vf_on_world_done()
{
    ForeverLookAtWorldDone();
    __try
    {
        OnWorldDone();
    }
    __except (GuardFilter(GetExceptionCode(), "world hook"))
    {
        g_failed = true;
    }
}

__declspec(naked) static void WorldRenderThunk()
{
    __asm {
        push ecx
        call vf_on_frame_begin
        pop ecx
        call dword ptr [g_worldRenderTarget]
        pushad
        call vf_on_frame_end
        popad
        ret
    }
}

__declspec(naked) static void OpaqueM2PassThunk()
{
    __asm {
        pushad
        call vf_on_opaque_begin
        popad
        push dword ptr [esp + 4]
        call dword ptr [g_opaqueM2PassTarget]
        pushad
        call vf_on_opaque_done
        popad
        ret 4
    }
}

__declspec(naked) static void OpaqueFirstListThunk()
{
    __asm {
        push 0
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        push ecx
        call vf_draw_opaque_list
        add esp, 0x18
        ret 0x10
    }
}

__declspec(naked) static void OpaqueSecondListThunk()
{
    __asm {
        push 1
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        push ecx
        call vf_draw_opaque_list
        add esp, 0x18
        ret 0x10
    }
}

__declspec(naked) static void LiquidSurfaceThunk()
{
    __asm {
        pushad
        call vf_on_liquid_begin
        popad
        call dword ptr [g_liquidSurfaceTarget]
        pushad
        call vf_on_liquid_end
        call vf_on_transparents_begin
        popad
        ret
    }
}

__declspec(naked) static void M2BatchFogThunk()
{
    __asm {
        cmp dword ptr [g_m2BatchFogObserved], 0
        je forward
        pushad
        lea eax, [esp + 0x24]
        push eax
        push dword ptr [esp + 0x8]
        call vf_on_m2_batch_fog
        add esp, 8
        popad
    forward:
        jmp dword ptr [g_m2BatchFogTarget]
    }
}

__declspec(naked) static void M2UnfoggedBatchThunk()
{
    __asm {
        cmp dword ptr [g_m2BatchFogObserved], 0
        je forward
        pushad
        lea eax, [esp + 0x24]
        push eax
        push dword ptr [esp + 0x8]
        call vf_on_m2_unfogged_batch
        add esp, 8
        popad
    forward:
        jmp dword ptr [g_m2FogUploadTarget]
    }
}

void CallGlarePassUnlessDrawn()
{
    if (g_transparentFog.glareDrawn)
    {
        ++g_transparentFogStats.glareCallsSkipped;
        return;
    }
    ++g_transparentFogStats.glareCallsPassed;
    reinterpret_cast<void(__cdecl*)()>(g_glarePassTarget)();
}

static void __cdecl GlarePassThunk()
{
    CallGlarePassUnlessDrawn();
    g_transparentFog.glareReturned = true;
    __try
    {
        DrawFogBeforeWorldText();
    }
    __except (GuardFilter(GetExceptionCode(), "fog after the glare"))
    {
        g_failed = true;
    }
}

using ParticleDrawFn = void(__fastcall*)(void* emitter, void* unusedEdx, void* vertices, uint32_t format,
                                         uint32_t vertexCount, uint32_t indexCount);

static void __fastcall ParticleDrawThunk(void* emitter, void* unusedEdx, void* vertices, uint32_t format,
                                         uint32_t vertexCount, uint32_t indexCount)
{
    BeginDrawingParticles(g_particleOrigins ? engine::OriginOfParticles(emitter, g_modelOfBatch) : ParticleOrigin{});
    reinterpret_cast<ParticleDrawFn>(engine::kParticleDrawTarget)(emitter, unusedEdx, vertices, format, vertexCount,
                                                                  indexCount);
    EndDrawingParticles();
}

const void* RetargetM2BatchFogThunk(uintptr_t target)
{
    g_m2BatchFogTarget = target;
    return reinterpret_cast<const void*>(&M2BatchFogThunk);
}

const void* RetargetM2UnfoggedBatchThunk(uintptr_t target)
{
    g_m2FogUploadTarget = target;
    return reinterpret_cast<const void*>(&M2UnfoggedBatchThunk);
}

const void* RetargetGlarePassThunk(uintptr_t target)
{
    g_glarePassTarget = target;
    return reinterpret_cast<const void*>(&GlarePassThunk);
}

__declspec(naked) static void ScreenEffectsThunk()
{
    __asm {
        pushad
        call vf_on_world_done
        popad
        jmp dword ptr [g_screenEffectsTarget]
    }
}

static void __cdecl UnderwaterWeatherThunk()
{
    if (!HidesWeatherUnderWater())
        reinterpret_cast<void(__cdecl*)()>(engine::kWeatherDrawTarget)();
}

__declspec(naked) static void WaterPassThunk()
{
    __asm {
        push ecx
        push ecx
        call vf_on_water_pass_begin
        add esp, 4
        pop ecx
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        call dword ptr [g_waterPassTarget]
        pushad
        call vf_on_water_pass_end
        popad
        ret 8
    }
}

const void* RetargetWaterPassThunk(uintptr_t target)
{
    g_waterPassTarget = target;
    return reinterpret_cast<const void*>(&WaterPassThunk);
}

void ReuseWaterPassBeginArgumentSlot(bool reuse)
{
    g_waterPassBeginReusesArgumentSlot = reuse;
}

template <uintptr_t Render>
static void __fastcall WaterMaterialRenderHook(void* material, void*, void* environment, void* geometry, void* aux,
                                               const float* cameraPosition, const float* world, const float* bounds,
                                               void* liquidSettings)
{
    const bool tagged = TagArmedWaterDraw(liquidSettings);
    if (tagged && g_mirror.hooked && !g_mirror.failed)
        NoteWaterInABuilding(liquidSettings, geometry, world, bounds);
    __try
    {
        reinterpret_cast<WaterMaterialRenderFn>(Render)(material, environment, geometry, aux, cameraPosition, world,
                                                        bounds, liquidSettings);
    }
    __finally
    {
        if (tagged)
            UntagArmedWaterDraw();
    }
}

static void DrawFogBeforeWorldTextAfterTheGlare()
{
    if (g_transparentFogHooksInstalled && !g_transparentFog.glareReturned)
    {
        ++g_transparentFogStats.worldTextBeforeGlare;
        return;
    }
    DrawFogBeforeWorldText();
}

static void __cdecl WorldTextDrawThunk(void* batch)
{
    __try
    {
        DrawFogBeforeWorldTextAfterTheGlare();
    }
    __except (GuardFilter(GetExceptionCode(), "world text fog hook"))
    {
        g_failed = true;
    }
    FogDevice* device = nullptr;
    __try
    {
        if (!g_failed && !LuxvelumSwitchedOff() && GlobalConfig().Get().enable)
            device = g_worldClient->device();
        SuppressDepthWrite(device, true);
    }
    __except (GuardFilter(GetExceptionCode(), "world text depth hook"))
    {
        g_failed = true;
    }
    __try
    {
        reinterpret_cast<void(__cdecl*)(void*)>(g_worldTextDrawTarget)(batch);
    }
    __finally
    {
        SuppressDepthWrite(device, false);
    }
}

const void* RetargetWorldTextDrawThunk(uintptr_t target)
{
    g_worldTextDrawTarget = target;
    return reinterpret_cast<const void*>(&WorldTextDrawThunk);
}

namespace
{
struct PointerSlot
{
    uintptr_t slot;
    uintptr_t original;
    const void* hook;
};

uintptr_t SlotValue(uintptr_t slot)
{
    return *reinterpret_cast<const uintptr_t*>(slot);
}

bool ExchangeSlot(uintptr_t slot, uintptr_t expected, uintptr_t replacement)
{
    DWORD old;
    if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), PAGE_READWRITE, &old))
        return false;
    const LONG previous = InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(slot),
                                                     static_cast<LONG>(replacement), static_cast<LONG>(expected));
    VirtualProtect(reinterpret_cast<void*>(slot), sizeof(uintptr_t), old, &old);
    return static_cast<uintptr_t>(previous) == expected;
}

void RestoreSlots(const PointerSlot* slots, int count)
{
    for (int i = 0; i < count; ++i)
        ExchangeSlot(slots[i].slot, reinterpret_cast<uintptr_t>(slots[i].hook), slots[i].original);
}

template <size_t N>
bool SitesHoldTheClientCalls(const CallSite (&sites)[N], const char* what)
{
    for (const CallSite& s : sites)
        if (!SiteMatches(s.site, s.originalTarget))
        {
            VF_LOG_ERROR("%s call site 0x%08X differs from the 12340 client; hooks not installed", what,
                         static_cast<unsigned>(s.site));
            return false;
        }
    return true;
}

template <size_t N>
bool PatchCallSites(const CallSite (&sites)[N])
{
    int patched = 0;
    for (const CallSite& s : sites)
    {
        if (!PatchCallSite(s.site, s.originalTarget, s.thunk))
        {
            while (patched-- > 0)
                PatchCallSite(sites[patched].site, reinterpret_cast<uintptr_t>(sites[patched].thunk),
                              reinterpret_cast<const void*>(sites[patched].originalTarget));
            return false;
        }
        ++patched;
    }
    return true;
}

template <size_t N>
bool SlotsHoldTheClientRenders(const PointerSlot (&slots)[N])
{
    for (const PointerSlot& s : slots)
        if (SlotValue(s.slot) != s.original)
        {
            VF_LOG_ERROR("water material slot 0x%08X holds 0x%08X (expected 0x%08X); water hooks not installed",
                         static_cast<unsigned>(s.slot), static_cast<unsigned>(SlotValue(s.slot)),
                         static_cast<unsigned>(s.original));
            return false;
        }
    return true;
}

template <size_t N>
bool ReplaceSlots(const PointerSlot (&slots)[N])
{
    int replaced = 0;
    for (const PointerSlot& s : slots)
    {
        if (!ExchangeSlot(s.slot, s.original, reinterpret_cast<uintptr_t>(s.hook)))
        {
            RestoreSlots(slots, replaced);
            VF_LOG_ERROR("water material slot 0x%08X could not be replaced; water hooks not installed",
                         static_cast<unsigned>(s.slot));
            return false;
        }
        ++replaced;
    }
    return true;
}
}

GetProcAddressSlotHolds ClassifyGetProcAddressSlot(uintptr_t value)
{
    if (value == engine::kGetProcAddressThunk)
        return GetProcAddressSlotHolds::LoaderThunk;
    const uintptr_t resolved[] = {ExportedGetProcAddress("kernel32.dll"), ExportedGetProcAddress("kernelbase.dll")};
    for (uintptr_t getProcAddress : resolved)
        if (getProcAddress && value == getProcAddress)
            return GetProcAddressSlotHolds::ResolvedGetProcAddress;
    return GetProcAddressSlotHolds::ForeignCode;
}

bool InstallEngineHooks()
{
    auto* slot = reinterpret_cast<GetProcAddressFn*>(engine::kGetProcAddressSlot);
    const uintptr_t current = reinterpret_cast<uintptr_t>(*slot);
    const GetProcAddressSlotHolds holds = ClassifyGetProcAddressSlot(current);
    if (holds == GetProcAddressSlotHolds::ForeignCode)
    {
        VF_LOG_ERROR("GetProcAddress slot holds 0x%08X (neither the loader thunk 0x%08X nor the resolved "
                     "GetProcAddress); hooks not installed",
                     static_cast<unsigned>(current), static_cast<unsigned>(engine::kGetProcAddressThunk));
        return false;
    }
    const CallSite sites[] = {
        {engine::kWorldRenderSite, engine::kWorldRenderTarget, &WorldRenderThunk},
        {engine::kOpaqueM2PassSite, engine::kOpaqueM2PassTarget, &OpaqueM2PassThunk},
        {engine::kLiquidSurfaceSite, engine::kLiquidSurfaceTarget, &LiquidSurfaceThunk},
        {engine::kWorldTextDrawSite, engine::kWorldTextDrawTarget, &WorldTextDrawThunk},
        {engine::kScreenEffectsSite, engine::kScreenEffectsTarget, &ScreenEffectsThunk},
    };
    if (!SitesHoldTheClientCalls(sites, "world render") || !PatchCallSites(sites))
        return false;
    *slot = &GetProcAddressFilter;
    VF_LOG_INFO("engine hooks installed: GetProcAddress filter over %s, world render 0x%08X, opaque 0x%08X, liquid "
                "0x%08X, world done 0x%08X, world text 0x%08X",
                DescribeGetProcAddressSlot(holds), static_cast<unsigned>(engine::kWorldRenderSite),
                static_cast<unsigned>(engine::kOpaqueM2PassSite), static_cast<unsigned>(engine::kLiquidSurfaceSite),
                static_cast<unsigned>(engine::kScreenEffectsSite), static_cast<unsigned>(engine::kWorldTextDrawSite));
    return true;
}

void EnableForeverLookOnHookedClient()
{
    const bool worldDoneHooked =
        SiteMatches(engine::kScreenEffectsSite, reinterpret_cast<uintptr_t>(&ScreenEffectsThunk));
    const bool frameEndHooked = SiteMatches(engine::kWorldRenderSite, reinterpret_cast<uintptr_t>(&WorldRenderThunk));
    if (!worldDoneHooked || !frameEndHooked)
        VF_LOG_ERROR("the world render (0x%08X) or world done (0x%08X) call no longer reaches the DLL; Forever glow "
                     "and colour grading unavailable",
                     static_cast<unsigned>(engine::kWorldRenderSite),
                     static_cast<unsigned>(engine::kScreenEffectsSite));
    const bool glow = worldDoneHooked && frameEndHooked && engine::GlowPassColourLayoutMatches();
    const bool grading = worldDoneHooked && frameEndHooked && engine::GradingPlacementMatches();
    EnableForeverLook(&GameFogDevice, glow, grading, engine::GlueScreensReadable({}));
}

void InstallUnfoggedM2BatchHook()
{
    if (!engine::UnfoggedM2BatchLayoutMatches() ||
        !SiteMatches(engine::kM2UnfoggedBatchSite, engine::kM2FogUploadTarget) ||
        !PatchCallSite(engine::kM2UnfoggedBatchSite, engine::kM2FogUploadTarget,
                       reinterpret_cast<const void*>(&M2UnfoggedBatchThunk)))
    {
        VF_LOG_ERROR("unfogged M2 batch hook not installed: the client's call at 0x%08X differs from the 12340 "
                     "client; effects the client draws unfogged stay unfogged after the early fog",
                     static_cast<unsigned>(engine::kM2UnfoggedBatchSite));
        return;
    }
    VF_LOG_INFO("unfogged M2 batch hook installed at 0x%08X", static_cast<unsigned>(engine::kM2UnfoggedBatchSite));
}

void InstallCharacterLastHooks()
{
    const CallSite sites[] = {
        {kOpaqueFirstListSite, kOpaqueListDraw, &OpaqueFirstListThunk},
        {kOpaqueSecondListSite, kOpaqueListDraw, &OpaqueSecondListThunk},
    };
    if (!engine::OpaqueListLayoutMatches({}))
    {
        VF_LOG_ERROR("opaque M2 list hooks not installed: the client's opaque list code differs from the 12340 client; "
                     "the own character is drawn in the client's order");
        return;
    }
    if (!SitesHoldTheClientCalls(sites, "opaque M2 list") || !PatchCallSites(sites))
        return;
    g_characterLastInstalled = true;
    g_opaqueMaterialsReadable = engine::OpaqueMaterialLayoutMatches({});
    if (!g_opaqueMaterialsReadable)
        VF_LOG_ERROR("the client's M2 material reads differ from the 12340 client; water foams around plants that are "
                     "models");
    VF_LOG_INFO("opaque M2 list hooks installed at 0x%08X and 0x%08X; the own character is drawn last while god rays "
                "or water are on",
                static_cast<unsigned>(kOpaqueFirstListSite), static_cast<unsigned>(kOpaqueSecondListSite));
}

void InstallUnderwaterWeatherHook()
{
    if (!SiteMatches(engine::kUnderwaterWeatherSite, engine::kWeatherDrawTarget) ||
        !PatchCallSite(engine::kUnderwaterWeatherSite, engine::kWeatherDrawTarget,
                       reinterpret_cast<const void*>(&UnderwaterWeatherThunk)))
    {
        VF_LOG_ERROR("under-water weather hook not installed: the client's call at 0x%08X differs from the 12340 "
                     "client; rain and snow are drawn under water",
                     static_cast<unsigned>(engine::kUnderwaterWeatherSite));
        return;
    }
    VF_LOG_INFO("under-water weather hook installed at 0x%08X",
                static_cast<unsigned>(engine::kUnderwaterWeatherSite));
}

void InstallWeatherEffectHooks()
{
    g_weather.hooked = engine::WeatherEffectsLayoutMatches() &&
                       SitesHoldTheClientCalls(kWeatherSites, "weather effects") && PatchCallSites(kWeatherSites);
    if (!g_weather.hooked)
    {
        VF_LOG_ERROR("weather hooks not installed: the client's weather code differs from the 12340 client; wet ground "
                     "and lightning are off");
        return;
    }
    engine::ListenToTheWeather({&OnWeatherUpdated, &OnWeatherDrawn});
    VF_LOG_INFO("weather hooks installed at 0x%08X", static_cast<unsigned>(kWeatherSites[0].site));
    if (!engine::FootstepLayoutMatches() || !SitesHoldTheClientCalls(kFootstepSites, "footsteps in puddles") ||
        !PatchCallSites(kFootstepSites))
    {
        VF_LOG_ERROR("footstep hooks not installed: the client's footsteps differ from the 12340 client; steps in "
                     "puddles sound dry");
        return;
    }
    engine::ListenToTheFootsteps({&FootInPuddle, &OnFootfall});
    VF_LOG_INFO("footstep hooks installed at 0x%08X", static_cast<unsigned>(kFootstepSites[0].site));
}

bool InstallTransparentFogHooks()
{
    const CallSite sites[] = {
        {engine::kM2BatchFogSite, engine::kM2BatchFogTarget, &M2BatchFogThunk},
        {engine::kGlarePassSite, engine::kGlarePassTarget, &GlarePassThunk},
    };
    if (!engine::TransparentFogClientLayoutMatches())
    {
        VF_LOG_ERROR("transparent fog hooks not installed: the client's M2 fog or glare code differs from the 12340 "
                     "client; the fog is drawn after the world");
        return false;
    }
    if (!SitesHoldTheClientCalls(sites, "transparent fog") || !PatchCallSites(sites))
        return false;
    g_transparentFogHooksInstalled = true;
    g_objectFogPlacement = engine::M2ModelPlacementLayoutMatches();
    VF_LOG_INFO("transparent fog hooks installed: M2 batch fog 0x%08X, glare pass 0x%08X (TransparentFog=%d); "
                "see-through models fogged %s",
                static_cast<unsigned>(engine::kM2BatchFogSite), static_cast<unsigned>(engine::kGlarePassSite),
                GlobalConfig().Get().transparentFog ? 1 : 0,
                g_objectFogPlacement ? "at their own position" : "by one line for the screen");
    InstallUnfoggedM2BatchHook();
    return true;
}

void InstallParticleHooks()
{
    const CallSite sites[] = {
        {engine::kSceneParticleDrawSite, engine::kParticleDrawTarget, &ParticleDrawThunk},
        {engine::kEmitterParticleDrawSite, engine::kParticleDrawTarget, &ParticleDrawThunk},
    };
    if (!SitesHoldTheClientCalls(sites, "particle draw") || !PatchCallSites(sites))
    {
        VF_LOG_ERROR("particle hooks not installed; particles keep their hard edges");
        return;
    }
    g_particleOrigins = g_objectFogPlacement && engine::ParticleOriginLayoutMatches();
    if (!g_particleOrigins)
        VF_LOG_ERROR("the client's particle emitters differ from the 12340 client; effects on weapons may fade");
    VF_LOG_INFO("particle hooks installed at 0x%08X and 0x%08X (SoftParticles=%.2f)",
                static_cast<unsigned>(engine::kSceneParticleDrawSite),
                static_cast<unsigned>(engine::kEmitterParticleDrawSite), GlobalConfig().Get().softParticles);
}

void InstallTerrainLightHooks()
{
    CallSite sites[std::size(engine::kTerrainShaderSites)];
    for (size_t i = 0; i < std::size(sites); ++i)
        sites[i] = {engine::kTerrainShaderSites[i], engine::kTerrainShaderTarget,
                    reinterpret_cast<const void*>(&TerrainShaderThunk)};
    if (!SitesHoldTheClientCalls(sites, "terrain shader") || !PatchCallSites(sites))
    {
        VF_LOG_ERROR("terrain light hooks not installed; the ground keeps the client's torch light");
        return;
    }
    g_terrainLights.hooked = true;
    VF_LOG_INFO("terrain light hooks installed at %u calls of 0x%08X (TerrainLights=%d)",
                static_cast<unsigned>(std::size(sites)), static_cast<unsigned>(engine::kTerrainShaderTarget),
                GlobalConfig().Get().terrainLights ? 1 : 0);
}

void InstallWaterMirrorHooks()
{
    const CallSite sites[] = {
        {engine::kTerrainPassSite, engine::kTerrainPassTarget, &TerrainPassThunk},
        {engine::kMapObjectBatchCullSite, engine::kMapObjectBatchCullTarget, &MapObjectBatchCullThunk},
    };
    if (!engine::MirrorLayoutMatches({}) || !SitesHoldTheClientCalls(sites, "water mirror") ||
        !engine::OpenVisibleListSwitches() || !PatchCallSites(sites))
    {
        VF_LOG_ERROR("water mirror hooks not installed; the water reflects the screen only");
        return;
    }
    g_mirror.hooked = true;
    g_mirror.cullingHooked =
        SitesHoldTheClientCalls(kMirrorCullSites, "mirrored world culling") && PatchCallSites(kMirrorCullSites);
    if (!g_mirror.cullingHooked)
        VF_LOG_ERROR("the height of the water is unknown, so nothing is drawn mirrored");
    else
    {
        TellOfWaterInView(&NoteWaterInView);
        TellOfBuildingsInView(&NoteBuildingInView);
    }
    g_mirror.clippingHooked = MirrorClippingLayoutMatches() &&
                              SitesHoldTheClientCalls(kMirrorClipSites, "mirrored world clipping") &&
                              PatchCallSites(kMirrorClipSites);
    if (!g_mirror.clippingHooked)
        VF_LOG_ERROR("everything the client holds is drawn mirrored, which costs FPS in cities");
    VF_LOG_INFO("water mirror hooks installed at 0x%08X and 0x%08X (WaterMirror=%.2f)",
                static_cast<unsigned>(engine::kTerrainPassSite),
                static_cast<unsigned>(engine::kMapObjectBatchCullSite), GlobalConfig().Get().waterMirror);
}

FogFrameStatus LastFogFrameStatus()
{
    if (g_failed)
        return {false, "stopped after an exception, see Luxvelum.log"};
    if (LuxvelumSwitchedOff())
        return {false, kSwitchedOff};
    if (g_renderedLastFrame)
        return {true, ""};
    return {false, *g_fogNotDrawnReason ? g_fogNotDrawnReason : "waiting for the world to render"};
}

void InstallFarClipHooks()
{
    if (GlobalConfig().Get().farClipMax <= kFarClipMaxKeepsClientCap)
    {
        VF_LOG_INFO("far clip hooks not installed (FarClipMax=0)");
        return;
    }
    const uintptr_t sites[] = {engine::kFarClipCVarSetSite, engine::kFarClipMapLoadSite};
    for (uintptr_t site : sites)
        if (!SiteMatches(site, engine::kFarClipClamp))
        {
            VF_LOG_ERROR("far clip call site 0x%08X differs from the 12340 client; far clip left alone",
                         static_cast<unsigned>(site));
            return;
        }
    if (!PatchCallSite(sites[0], engine::kFarClipClamp, reinterpret_cast<const void*>(&vf_far_clip_clamp)))
        return;
    if (!PatchCallSite(sites[1], engine::kFarClipClamp, reinterpret_cast<const void*>(&vf_far_clip_clamp)))
    {
        PatchCallSite(sites[0], reinterpret_cast<uintptr_t>(&vf_far_clip_clamp),
                      reinterpret_cast<const void*>(engine::kFarClipClamp));
        return;
    }
    VF_LOG_INFO("far clip hooks installed at 0x%08X and 0x%08X (FarClipMax %.0f)", static_cast<unsigned>(sites[0]),
                static_cast<unsigned>(sites[1]), GlobalConfig().Get().farClipMax);
}

bool InstallWaterHooks()
{
    const PointerSlot slots[] = {
        {engine::kWaterMaterialRenderSlot, engine::kWaterMaterialRender,
         reinterpret_cast<const void*>(&WaterMaterialRenderHook<engine::kWaterMaterialRender>)},
        {engine::kWaterNoSpecMaterialRenderSlot, engine::kWaterNoSpecMaterialRender,
         reinterpret_cast<const void*>(&WaterMaterialRenderHook<engine::kWaterNoSpecMaterialRender>)},
    };
    if (!engine::WaterClientLayoutMatches())
    {
        VF_LOG_ERROR("water hooks not installed: the client's liquid code differs from the 12340 client");
        return false;
    }
    if (!SiteMatches(engine::kWaterPassSite, engine::kWaterPassTarget))
    {
        VF_LOG_ERROR("water pass call site 0x%08X differs from the 12340 client; water hooks not installed",
                     static_cast<unsigned>(engine::kWaterPassSite));
        return false;
    }
    if (!SlotsHoldTheClientRenders(slots) || !ReplaceSlots(slots))
        return false;
    if (!PatchCallSite(engine::kWaterPassSite, engine::kWaterPassTarget,
                       reinterpret_cast<const void*>(&WaterPassThunk)))
    {
        RestoreSlots(slots, static_cast<int>(sizeof(slots) / sizeof(slots[0])));
        VF_LOG_ERROR("water pass call site 0x%08X could not be patched; water hooks not installed",
                     static_cast<unsigned>(engine::kWaterPassSite));
        return false;
    }
    g_waterHooksInstalled = true;
    VF_LOG_INFO("water hooks installed: water pass 0x%08X, material render slots 0x%08X and 0x%08X",
                static_cast<unsigned>(engine::kWaterPassSite), static_cast<unsigned>(engine::kWaterMaterialRenderSlot),
                static_cast<unsigned>(engine::kWaterNoSpecMaterialRenderSlot));
    GlobalClientRippleSprites().Bind(reinterpret_cast<volatile int32_t*>(engine::kWaterRipplesCommandValue),
                                     ClientCodeView());
    return true;
}

void RecordHookedFogFrame(bool rendered, bool cameraUnderLiquid, const char* skip)
{
    RecordFogFrame(rendered, cameraUnderLiquid, skip);
}

void UseTestWorldClient(const FrameInputs& in, bool glowScreenEffectRuns)
{
    g_testWorldFrame = in;
    g_testGlowScreenEffectRuns = glowScreenEffectRuns;
    g_worldClient = &kTestOpaqueCaptureClient;
}

void SimulateFogHookFailure(bool failed)
{
    g_failed = failed;
}

void UseTestFogClient(const FrameInputs& in)
{
    g_testWorldFrame = in;
    g_testGlowScreenEffectRuns = true;
    g_worldClient = &kTestFogClient;
    g_transparentFogHooksInstalled = true;
}

engine::StockFog TestClientStockFog()
{
    return g_testStockFog;
}

void LogTransparentFogStatsAtFrameEnd()
{
    g_transparentFogStatsDue = true;
}

void ClearTransparentFogFailure()
{
    g_transparentFogFailed = false;
}

void SetTestClientStockFog(const engine::StockFog& fog)
{
    g_testStockFog = fog;
}

void UseTestWaterClient(const FrameInputs& in, const WaterInputs& water)
{
    g_testWaterFrame = in;
    g_testWaterInputs = water;
    g_waterClient = &kTestWaterClient;
    g_waterHooksInstalled = true;
}

unsigned TestWaterContactReads()
{
    return g_testWaterContactReads;
}

void RefuseTestWaterContacts(bool refused)
{
    g_testWaterContactsRefused = refused;
}

bool TagHookedWaterDraw(const void* liquidSettings)
{
    return TagArmedWaterDraw(liquidSettings);
}

void UntagHookedWaterDraw()
{
    UntagArmedWaterDraw();
}

WaterFrameStatus LastWaterFrameStatus()
{
    if (!g_waterHooksInstalled)
        return {false, "hooks not installed"};
    if (g_waterFailed)
        return {false, "stopped after an exception, see Luxvelum.log"};
    if (!GlobalConfig().Get().water)
        return {false, "off"};
    if (LuxvelumSwitchedOff())
        return {false, kSwitchedOff};
    return g_waterStatus;
}
