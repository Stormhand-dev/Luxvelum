#include "draw_order_survey.h"

#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <vector>

namespace
{
constexpr size_t kRunsTextSize = 1024;

const char* const kStageNames[kDrawStages] = {"opaque M2 pass", "M2 before the liquid", "M2 after the liquid"};
const char* const kKindNames[] = {"own", "attached", "other"};

float SquaredDistance(const float* a, const float* b)
{
    const float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    return d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
}

bool IsCharacter(DrawnModelKind kind)
{
    return kind != DrawnModelKind::Other;
}

int StageIndex(DrawStage stage)
{
    return static_cast<int>(stage);
}

struct Run
{
    DrawnModelKind kind;
    unsigned batches;
    float nearest;
    float farthest;
};

void Append(char* text, size_t size, size_t& used, const char* fmt, ...)
{
    if (used >= size)
        return;
    va_list args;
    va_start(args, fmt);
    const int written = std::vsnprintf(text + used, size - used, fmt, args);
    va_end(args);
    if (written > 0)
        used = std::min(size - 1, used + static_cast<size_t>(written));
}

void AppendRun(char* text, size_t size, size_t& used, const Run& run)
{
    Append(text, size, used, "%s%s %u (%.0f-%.0f yd)", used ? ", " : "", kKindNames[static_cast<int>(run.kind)],
           run.batches, run.nearest, run.farthest);
}
}

int CharacterRootIndex(const SurveyedBatch* batches, int count, const float* focus)
{
    int root = -1;
    float nearest = kCharacterRootFromFocus * kCharacterRootFromFocus;
    for (int i = 0; i < count; ++i)
    {
        const float d = SquaredDistance(batches[i].world, focus);
        if (d <= nearest)
        {
            nearest = d;
            root = i;
        }
    }
    return root;
}

DrawnModelKind KindOfDrawnModel(const SurveyedBatch& batch, const float* focus, const SurveyedBatch* characterRoot)
{
    if (!characterRoot)
        return DrawnModelKind::Other;
    if (batch.model == characterRoot->model)
        return DrawnModelKind::OwnCharacter;
    const bool sharesTheRootDistance = batch.cameraDistanceSquared == characterRoot->cameraDistanceSquared;
    const bool nearTheFocus = SquaredDistance(batch.world, focus) <= kAttachedModelFromFocus * kAttachedModelFromFocus;
    return sharesTheRootDistance && nearTheFocus ? DrawnModelKind::AttachedToTheCharacter : DrawnModelKind::Other;
}

DrawOrderSummary SummariseDrawOrder(const SurveyedBatch* batches, int count, const float* focus)
{
    DrawOrderSummary summary = {};
    const int rootIndex = CharacterRootIndex(batches, count, focus);
    const SurveyedBatch* root = rootIndex >= 0 ? &batches[rootIndex] : nullptr;
    summary.characterFound = root != nullptr;
    bool characterSeen[kDrawStages] = {};
    std::vector<uintptr_t> modelsAfter[kDrawStages];
    for (int i = 0; i < count; ++i)
    {
        const int stage = StageIndex(batches[i].stage);
        DrawOrderStage& s = summary.stages[stage];
        ++s.batches;
        if (IsCharacter(KindOfDrawnModel(batches[i], focus, root)))
        {
            ++s.characterBatches;
            characterSeen[stage] = true;
        }
        else if (characterSeen[stage])
        {
            ++s.otherBatchesAfterTheCharacter;
            modelsAfter[stage].push_back(batches[i].model);
        }
        else
        {
            ++s.otherBatchesBeforeTheCharacter;
        }
    }
    for (int stage = 0; stage < kDrawStages; ++stage)
    {
        std::vector<uintptr_t>& models = modelsAfter[stage];
        std::sort(models.begin(), models.end());
        summary.stages[stage].otherModelsAfterTheCharacter =
            static_cast<unsigned>(std::unique(models.begin(), models.end()) - models.begin());
    }
    return summary;
}

void DescribeDrawOrderRuns(const SurveyedBatch* batches, int count, const float* focus, DrawStage stage, char* text,
                           size_t size)
{
    if (!size)
        return;
    text[0] = '\0';
    const int rootIndex = CharacterRootIndex(batches, count, focus);
    const SurveyedBatch* root = rootIndex >= 0 ? &batches[rootIndex] : nullptr;
    size_t used = 0;
    int runs = 0;
    int hiddenRuns = 0;
    Run run = {};
    bool open = false;
    auto closeRun = [&]() {
        if (!open)
            return;
        if (runs < kDescribedRunsPerStage)
            AppendRun(text, size, used, run);
        else
            ++hiddenRuns;
        ++runs;
        open = false;
    };
    for (int i = 0; i < count; ++i)
    {
        if (batches[i].stage != stage)
            continue;
        const DrawnModelKind kind = KindOfDrawnModel(batches[i], focus, root);
        const float distance = std::sqrt(std::max(0.0f, batches[i].cameraDistanceSquared));
        if (open && run.kind == kind)
        {
            ++run.batches;
            run.nearest = std::min(run.nearest, distance);
            run.farthest = std::max(run.farthest, distance);
            continue;
        }
        closeRun();
        run = {kind, 1, distance, distance};
        open = true;
    }
    closeRun();
    if (hiddenRuns)
        Append(text, size, used, ", %d more runs", hiddenRuns);
    if (!runs)
        Append(text, size, used, "none");
}

void DrawOrderSurvey::BeginFrame(unsigned long nowMs, bool hooksReady)
{
    m_count = 0;
    m_dropped = 0;
    m_stage = DrawStage::OpaqueModels;
    m_surveying = false;
    if (!hooksReady || m_surveys >= kDrawOrderSurveysPerSession)
        return;
    if (!m_started)
    {
        m_started = true;
        m_startMs = nowMs;
        m_lastSurveyMs = nowMs;
        return;
    }
    const bool firstDue = m_surveys == 0 && nowMs - m_startMs >= kFirstDrawOrderSurveyMs;
    const bool nextDue = m_surveys > 0 && nowMs - m_lastSurveyMs >= kDrawOrderSurveyIntervalMs;
    m_surveying = firstDue || nextDue;
    if (m_surveying)
        m_lastSurveyMs = nowMs;
}

void DrawOrderSurvey::Record(uintptr_t model, const float* world, float cameraDistanceSquared)
{
    if (!m_surveying)
        return;
    if (m_count >= kSurveyedBatchesPerFrame)
    {
        ++m_dropped;
        return;
    }
    SurveyedBatch& batch = m_batches[m_count++];
    batch.model = model;
    std::copy(world, world + 3, batch.world);
    batch.cameraDistanceSquared = cameraDistanceSquared;
    batch.stage = m_stage;
}

void DrawOrderSurvey::FinishFrame(const float* focus, bool focusReadable)
{
    if (!m_surveying)
        return;
    m_surveying = false;
    ++m_surveys;
    if (!focusReadable)
    {
        VF_LOG_INFO("draw order survey %d: the camera focus is unreadable; %d M2 batches", m_surveys, m_count);
        return;
    }
    const DrawOrderSummary summary = SummariseDrawOrder(m_batches, m_count, focus);
    const int rootIndex = CharacterRootIndex(m_batches, m_count, focus);
    const float rootDistance =
        rootIndex >= 0 ? std::sqrt(std::max(0.0f, m_batches[rootIndex].cameraDistanceSquared)) : 0.0f;
    VF_LOG_INFO("draw order survey %d: %d M2 batches (%u past the record), focus (%.1f %.1f %.1f), own character %s "
                "at %.1f yd from the camera",
                m_surveys, m_count, m_dropped, focus[0], focus[1], focus[2],
                summary.characterFound ? "found" : "not among the M2 batches", rootDistance);
    char runs[kRunsTextSize];
    for (int stage = 0; stage < kDrawStages; ++stage)
    {
        const DrawOrderStage& s = summary.stages[stage];
        VF_LOG_INFO("  %s: %u batches, %u of the character; other batches %u before it and %u after it, from %u "
                    "models",
                    kStageNames[stage], s.batches, s.characterBatches, s.otherBatchesBeforeTheCharacter,
                    s.otherBatchesAfterTheCharacter, s.otherModelsAfterTheCharacter);
        DescribeDrawOrderRuns(m_batches, m_count, focus, static_cast<DrawStage>(stage), runs, sizeof(runs));
        VF_LOG_INFO("    order: %s", runs);
    }
}
