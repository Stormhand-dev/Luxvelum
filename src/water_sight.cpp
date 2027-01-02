#include "water_sight.h"

#include <algorithm>

void WaterInView::Note(float share)
{
    m_share = share;
    m_hardlyAnyFrames =
        share < kHardlyAnyWater ? std::min(m_hardlyAnyFrames + 1, kSmallWaterFramesBeforeTheMirrorRests) : 0;
    if (m_buildings && share >= kWaterLargeEnoughForTheMirror)
    {
        m_smallFrames = 0;
        m_rests = false;
    }
    else if (!m_buildings || share < kWaterTooSmallForTheMirror)
    {
        m_smallFrames = std::min(m_smallFrames + 1, kSmallWaterFramesBeforeTheMirrorRests);
        m_rests = m_rests || m_smallFrames == kSmallWaterFramesBeforeTheMirrorRests;
    }
    m_shownFrames = std::clamp(m_shownFrames + (m_rests ? -1 : 1), 0, kFramesToFadeTheMirror);
}

void WaterInView::Forget()
{
    const bool buildings = m_buildings;
    *this = {};
    m_buildings = buildings;
}

void WaterSight::Release()
{
    for (Count& count : m_counts)
    {
        if (count.query)
            count.query->Release();
        count = {};
    }
    m_seen.Forget();
    m_next = 0;
    m_oldest = 0;
    m_open = false;
    m_unsupported = false;
}

void WaterSight::Collect()
{
    while (m_counts[m_oldest].pending)
    {
        Count& count = m_counts[m_oldest];
        DWORD drawn = 0;
        const HRESULT result = count.query->GetData(&drawn, sizeof(drawn), 0);
        if (result == S_FALSE)
            return;
        count.pending = false;
        m_oldest = (m_oldest + 1) % kCounts;
        if (result == S_OK && count.samples > 0.0f)
            m_seen.Note(static_cast<float>(drawn) / count.samples);
        else
            m_seen.Forget();
    }
}

void WaterSight::Begin(IDirect3DDevice9* dev, float samples)
{
    Collect();
    Count& count = m_counts[m_next];
    if (m_unsupported || m_open || count.pending)
        return;
    if (!count.query && FAILED(dev->CreateQuery(D3DQUERYTYPE_OCCLUSION, &count.query)))
    {
        count.query = nullptr;
        m_unsupported = true;
        m_seen.Forget();
        return;
    }
    count.samples = samples;
    m_open = SUCCEEDED(count.query->Issue(D3DISSUE_BEGIN));
}

void WaterSight::End()
{
    if (!m_open)
        return;
    m_open = false;
    Count& count = m_counts[m_next];
    count.pending = SUCCEEDED(count.query->Issue(D3DISSUE_END));
    if (count.pending)
        m_next = (m_next + 1) % kCounts;
}
