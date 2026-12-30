#include "water_mirror.h"

#include "log.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr D3DFORMAT kReadableDepth = static_cast<D3DFORMAT>(MAKEFOURCC('I', 'N', 'T', 'Z'));
constexpr float kSameBodyYards = 2.0f;
constexpr float kTakeOverShare = 1.5f;
constexpr float kSteepestBodyYards = 4.0f;
constexpr float kLeastReach = 1.0f;
constexpr float kFarthestReach = 40.0f;
constexpr float kClipBelowPlane = 0.05f;
constexpr double kLeastPivot = 1.0e-12;
constexpr DWORD kMirrorClipPlane = 5;

template <typename T>
void SafeRelease(T*& object)
{
    if (object)
        object->Release();
    object = nullptr;
}

void Multiply(const float* a, const float* b, float* out)
{
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += static_cast<double>(a[row * 4 + k]) * b[k * 4 + column];
            out[row * 4 + column] = static_cast<float>(sum);
        }
}

bool Invert(const float* matrix, double (&out)[16])
{
    double work[4][8] = {};
    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 4; ++column)
            work[row][column] = matrix[row * 4 + column];
        work[row][4 + row] = 1.0;
    }
    for (int column = 0; column < 4; ++column)
    {
        int pivot = column;
        for (int row = column + 1; row < 4; ++row)
            if (std::fabs(work[row][column]) > std::fabs(work[pivot][column]))
                pivot = row;
        if (!(std::fabs(work[pivot][column]) > kLeastPivot))
            return false;
        std::swap(work[pivot], work[column]);
        const double scale = 1.0 / work[column][column];
        for (double& value : work[column])
            value *= scale;
        for (int row = 0; row < 4; ++row)
        {
            const double factor = work[row][column];
            if (row == column || factor == 0.0)
                continue;
            for (int k = 0; k < 8; ++k)
                work[row][k] -= factor * work[column][k];
        }
    }
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
            out[row * 4 + column] = work[row][4 + column];
    return true;
}

bool FromMirroredToClientView(const float* view, const float* mirroredView, double (&out)[16])
{
    double inverse[16];
    if (!Invert(mirroredView, inverse))
        return false;
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
        {
            out[row * 4 + column] = 0.0;
            for (int k = 0; k < 4; ++k)
                out[row * 4 + column] += inverse[row * 4 + k] * view[k * 4 + column];
        }
    return true;
}
}

void MirrorPlanePicker::Add(const float* box, const float* camera)
{
    const float height = 0.5f * (box[2] + box[5]);
    if (!std::isfinite(height) || box[5] - box[2] > kSteepestBodyYards)
        return;
    const float size = 0.5f * std::hypot(box[3] - box[0], box[4] - box[1]);
    const float reach = std::clamp(size, kLeastReach, kFarthestReach);
    const float apart[3] = {camera[0] - std::clamp(camera[0], box[0], std::max(box[0], box[3])),
                            camera[1] - std::clamp(camera[1], box[1], std::max(box[1], box[4])), camera[2] - height};
    const float squaredDistance = apart[0] * apart[0] + apart[1] * apart[1] + apart[2] * apart[2];
    const float weight = reach * reach / std::max(squaredDistance, reach * reach);
    for (Body& body : m_bodies)
    {
        if (body.weight > 0.0f && std::fabs(body.Height() - height) >= kSameBodyYards)
            continue;
        body.weight += weight;
        body.weightedHeight += weight * height;
        return;
    }
}

bool MirrorPlanePicker::Pick(float& height)
{
    const Body* heaviest = nullptr;
    const Body* held = nullptr;
    for (const Body& body : m_bodies)
    {
        if (!(body.weight > 0.0f))
            continue;
        if (!heaviest || body.weight > heaviest->weight)
            heaviest = &body;
        if (m_held && std::fabs(body.Height() - m_heldHeight) < kSameBodyYards)
            held = &body;
    }
    if (held && heaviest->weight < held->weight * kTakeOverShare)
        heaviest = held;
    m_held = heaviest != nullptr;
    if (heaviest)
        height = m_heldHeight = heaviest->Height();
    std::fill(std::begin(m_bodies), std::end(m_bodies), Body());
    return m_held;
}

bool MirrorTheCamera(const float* cameraRelativeView, const float* d3dProjection, float cameraHeight,
                     float planeHeight, MirrorView& out)
{
    const float plane = planeHeight - cameraHeight;
    if (!(plane < -kLeastMirrorCameraHeight))
        return false;
    const float mirror[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 2.0f * plane, 1};
    Multiply(mirror, cameraRelativeView, out.view);
    std::copy_n(d3dProjection, 16, out.projection);
    for (int row = 0; row < 4; ++row)
        out.projection[row * 4] = -out.projection[row * 4];
    float clip[16];
    double inverse[16];
    Multiply(out.view, out.projection, clip);
    if (!Invert(clip, inverse))
        return false;
    const double above[4] = {0.0, 0.0, 1.0, static_cast<double>(kClipBelowPlane) - plane};
    for (int row = 0; row < 4; ++row)
    {
        double sum = 0.0;
        for (int column = 0; column < 4; ++column)
            sum += inverse[row * 4 + column] * above[column];
        out.clipPlane[row] = static_cast<float>(sum);
    }
    out.planeHeight = planeHeight;
    return true;
}

bool MirrorShadowRows(const float* cameraRelativeView, const float* mirroredView, const float (*rows)[4], int count,
                      float (*out)[4])
{
    double toClient[16];
    if (!FromMirroredToClientView(cameraRelativeView, mirroredView, toClient))
        return false;
    for (int row = 0; row < count; ++row)
        for (int axis = 0; axis < 4; ++axis)
        {
            double sum = 0.0;
            for (int column = 0; column < 4; ++column)
                sum += toClient[axis * 4 + column] * rows[row][column];
            out[row][axis] = static_cast<float>(sum);
        }
    return true;
}

bool MirrorViewDirection(const float* cameraRelativeView, const float* mirroredView, const float* direction,
                         float* out)
{
    double toMirrored[16];
    if (!FromMirroredToClientView(mirroredView, cameraRelativeView, toMirrored))
        return false;
    for (int column = 0; column < 3; ++column)
        out[column] = static_cast<float>(direction[0] * toMirrored[column] + direction[1] * toMirrored[4 + column] +
                                         direction[2] * toMirrored[8 + column]);
    return true;
}

bool MirrorBehindTheView(const float* cameraRelativeView, const MirrorView& mirrored, float* projection)
{
    double toMirrored[16];
    if (!FromMirroredToClientView(mirrored.view, cameraRelativeView, toMirrored))
        return false;
    float fromView[16];
    for (int i = 0; i < 16; ++i)
        fromView[i] = static_cast<float>(toMirrored[i]);
    Multiply(fromView, mirrored.projection, projection);
    return true;
}

WaterMirror::~WaterMirror()
{
    Release();
}

void WaterMirror::Release()
{
    SafeRelease(m_colour);
    SafeRelease(m_depth);
    SafeRelease(m_clientColour);
    SafeRelease(m_clientDepth);
    m_width = m_height = 0;
    m_drawing = m_drawn = m_unavailable = false;
}

bool WaterMirror::Prepare(IDirect3DDevice9* dev, UINT width, UINT height)
{
    if (m_colour && m_width == width && m_height == height)
        return true;
    if (m_unavailable)
        return false;
    SafeRelease(m_colour);
    SafeRelease(m_depth);
    if (FAILED(dev->CreateTexture(width, height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                  &m_colour, nullptr)) ||
        FAILED(dev->CreateTexture(width, height, 1, D3DUSAGE_DEPTHSTENCIL, kReadableDepth, D3DPOOL_DEFAULT, &m_depth,
                                  nullptr)))
    {
        SafeRelease(m_colour);
        SafeRelease(m_depth);
        m_unavailable = true;
        VF_LOG_ERROR("water mirror: %ux%u targets could not be created; the water reflects the screen", width, height);
        return false;
    }
    m_width = width;
    m_height = height;
    VF_LOG_INFO("water mirror: %ux%u targets created", width, height);
    return true;
}

HRESULT WaterMirror::UseClientDepths(IDirect3DDevice9* dev)
{
    const D3DVIEWPORT9 whole = {0, 0, m_width, m_height, m_clientViewport.MinZ, m_clientViewport.MaxZ};
    m_depths = {whole.MinZ, whole.MaxZ - whole.MinZ};
    return dev->SetViewport(&whole);
}

HRESULT WaterMirror::SetClientViewport(IDirect3DDevice9* dev, const D3DVIEWPORT9& viewport)
{
    m_clientViewport = viewport;
    return UseClientDepths(dev);
}

bool WaterMirror::Bind(IDirect3DDevice9* dev)
{
    IDirect3DSurface9* colour = nullptr;
    IDirect3DSurface9* depth = nullptr;
    m_colour->GetSurfaceLevel(0, &colour);
    m_depth->GetSurfaceLevel(0, &depth);
    dev->GetRenderTarget(0, &m_clientColour);
    dev->GetDepthStencilSurface(&m_clientDepth);
    dev->GetViewport(&m_clientViewport);
    dev->GetClipPlane(kMirrorClipPlane, m_clientClipPlane);
    dev->GetRenderState(D3DRS_CLIPPLANEENABLE, &m_clientClipPlanes);
    dev->GetRenderState(D3DRS_SCISSORTESTENABLE, &m_clientScissor);
    dev->GetScissorRect(&m_clientScissorRect);
    dev->SetDepthStencilSurface(nullptr);
    const bool bound = colour && depth && m_clientColour && SUCCEEDED(dev->SetRenderTarget(0, colour)) &&
                       SUCCEEDED(dev->SetDepthStencilSurface(depth)) && SUCCEEDED(UseClientDepths(dev));
    SafeRelease(colour);
    SafeRelease(depth);
    if (!bound)
    {
        RestoreTargets(dev);
        return false;
    }
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    dev->SetClipPlane(kMirrorClipPlane, m_waterClipPlane);
    dev->SetRenderState(D3DRS_CLIPPLANEENABLE, m_clientClipPlanes | (1u << kMirrorClipPlane));
    m_drawing = true;
    return true;
}

bool WaterMirror::Begin(IDirect3DDevice9* dev, UINT width, UINT height, const MirrorView& view)
{
    m_drawn = false;
    std::copy_n(view.clipPlane, 4, m_waterClipPlane);
    m_planeHeight = view.planeHeight;
    if (m_drawing || !Prepare(dev, width, height) || !Bind(dev))
        return false;
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0f, 0);
    return true;
}

bool WaterMirror::Continue(IDirect3DDevice9* dev)
{
    return m_drawn && !m_drawing && Bind(dev);
}

DWORD WaterMirror::ClipPlanesWith(DWORD clientPlanes)
{
    m_clientClipPlanes = clientPlanes;
    return clientPlanes | (1u << kMirrorClipPlane);
}

DWORD WaterMirror::ScissorTestInsteadOf(DWORD clientTest)
{
    m_clientScissor = clientTest;
    return FALSE;
}

void WaterMirror::RestoreTargets(IDirect3DDevice9* dev)
{
    dev->SetDepthStencilSurface(nullptr);
    if (m_clientColour)
        dev->SetRenderTarget(0, m_clientColour);
    dev->SetDepthStencilSurface(m_clientDepth);
    dev->SetViewport(&m_clientViewport);
    dev->SetScissorRect(&m_clientScissorRect);
    SafeRelease(m_clientColour);
    SafeRelease(m_clientDepth);
}

void WaterMirror::End(IDirect3DDevice9* dev)
{
    if (!m_drawing)
        return;
    m_drawing = false;
    RestoreTargets(dev);
    dev->SetClipPlane(kMirrorClipPlane, m_clientClipPlane);
    dev->SetRenderState(D3DRS_CLIPPLANEENABLE, m_clientClipPlanes);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, m_clientScissor);
    m_drawn = true;
}
