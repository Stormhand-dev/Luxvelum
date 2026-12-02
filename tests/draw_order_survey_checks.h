#pragma once

namespace draw_order_survey_checks
{
constexpr uintptr_t kTree = 0x1000;
constexpr uintptr_t kOtherTree = 0x2000;
constexpr uintptr_t kCharacter = 0x3000;
constexpr uintptr_t kStaff = 0x4000;
constexpr uintptr_t kNeighbour = 0x5000;
constexpr float kCharacterDistanceSquared = 36.0f;

SurveyedBatch Batch(uintptr_t model, float x, float y, float z, float distanceSquared, DrawStage stage)
{
    return {model, {x, y, z}, distanceSquared, stage};
}

void CheckTheOwnCharacterIsFoundInTheDrawOrder()
{
    const float focus[3] = {100.0f, 200.0f, 50.0f};
    const SurveyedBatch batches[] = {
        Batch(kTree, 130.0f, 200.0f, 50.0f, 900.0f, DrawStage::OpaqueModels),
        Batch(kStaff, 100.5f, 200.2f, 51.5f, kCharacterDistanceSquared, DrawStage::OpaqueModels),
        Batch(kCharacter, 100.1f, 200.0f, 50.0f, kCharacterDistanceSquared, DrawStage::OpaqueModels),
        Batch(kCharacter, 100.1f, 200.0f, 50.0f, kCharacterDistanceSquared, DrawStage::OpaqueModels),
        Batch(kOtherTree, 160.0f, 200.0f, 50.0f, 3600.0f, DrawStage::OpaqueModels),
        Batch(kTree, 130.0f, 200.0f, 50.0f, 900.0f, DrawStage::OpaqueModels),
        Batch(kNeighbour, 101.0f, 201.0f, 50.0f, 40.0f, DrawStage::OpaqueModels),
        Batch(kTree, 130.0f, 200.0f, 50.0f, 900.0f, DrawStage::AfterTheLiquid),
    };
    const int count = static_cast<int>(sizeof(batches) / sizeof(batches[0]));
    const DrawOrderSummary summary = SummariseDrawOrder(batches, count, focus);
    const DrawOrderStage& opaque = summary.stages[static_cast<int>(DrawStage::OpaqueModels)];
    const DrawOrderStage& after = summary.stages[static_cast<int>(DrawStage::AfterTheLiquid)];
    char runs[256];
    DescribeDrawOrderRuns(batches, count, focus, DrawStage::OpaqueModels, runs, sizeof(runs));
    std::printf("     draw order: opaque %u batches, %u of the character, %u other before, %u other after from %u "
                "models; runs %s\n",
                opaque.batches, opaque.characterBatches, opaque.otherBatchesBeforeTheCharacter,
                opaque.otherBatchesAfterTheCharacter, opaque.otherModelsAfterTheCharacter, runs);
    Check(summary.characterFound && opaque.batches == 7 && opaque.characterBatches == 3 &&
              opaque.otherBatchesBeforeTheCharacter == 1 && opaque.otherBatchesAfterTheCharacter == 3 &&
              opaque.otherModelsAfterTheCharacter == 3 && after.batches == 1 && after.characterBatches == 0,
          "the draw order survey finds the model standing on the camera focus, counts a model sharing its camera "
          "distance near the focus as attached to it, and counts the other batches and models drawn after it");
    Check(std::strncmp(runs, "other 1 (30-30 yd), attached 1 (6-6 yd), own 2 (6-6 yd), other 3", 64) == 0,
          "the draw order survey describes the opaque pass as runs of the own character and the other models");
    const float elsewhere[3] = {0.0f, 0.0f, 0.0f};
    const DrawOrderSummary absent = SummariseDrawOrder(batches, count, elsewhere);
    Check(!absent.characterFound &&
              absent.stages[static_cast<int>(DrawStage::OpaqueModels)].otherBatchesBeforeTheCharacter == 7,
          "without a model on the camera focus the draw order survey counts every batch as another model");
}
}
