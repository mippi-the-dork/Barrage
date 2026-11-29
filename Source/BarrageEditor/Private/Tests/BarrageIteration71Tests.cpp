#include "Misc/AutomationTest.h"
#include "BarragePreviewReportSettings.h"
#include "../BarragePreviewVisuals.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage71PreviewVisualBudgetDefaults,
    "Barrage.Editor.Preview.VisualBudgetDefaultsFourfold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBarrage71PreviewVisualBudgetDefaults::RunTest(const FString&)
{
    const UBarragePreviewReportSettings* Defaults = GetDefault<UBarragePreviewReportSettings>();
    TestEqual(TEXT("Projectile draw cap raised from 1536 to 6144"), Defaults->MaxPreviewDrawnProjectiles, 6144);
    TestEqual(TEXT("Trail draw cap raised from 320 to 1280"), Defaults->MaxPreviewTrajectoryTrails, 1280);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage71PreviewVisualBudgetIndependence,
    "Barrage.Editor.Preview.VisualBudgetsIndependentAndClamped",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBarrage71PreviewVisualBudgetIndependence::RunTest(const FString&)
{
    const FIntPoint Default = FBarragePreviewVisuals::ResolveDrawBudgets(6144, 1280);
    TestEqual(TEXT("Normal projectile capacity"), Default.X, 6144);
    TestEqual(TEXT("Normal trail capacity"), Default.Y, 1280);
    const FIntPoint Custom = FBarragePreviewVisuals::ResolveDrawBudgets(4096, 2048);
    TestEqual(TEXT("Custom projectile capacity"), Custom.X, 4096);
    TestEqual(TEXT("Custom trail capacity"), Custom.Y, 2048);
    const FIntPoint TrailsClamped = FBarragePreviewVisuals::ResolveDrawBudgets(100, 500);
    TestEqual(TEXT("Trail limit never draws beyond projectile visibility"), TrailsClamped.Y, 100);
    const FIntPoint BadValues = FBarragePreviewVisuals::ResolveDrawBudgets(-1, -30);
    TestEqual(TEXT("Invalid projectile cap stays safe"), BadValues.X, 1);
    TestEqual(TEXT("Negative trail cap means none"), BadValues.Y, 0);
    return true;
}
#endif
