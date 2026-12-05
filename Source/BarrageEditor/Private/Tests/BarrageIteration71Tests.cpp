#include "Misc/AutomationTest.h"
#include "BarragePreviewReportSettings.h"
#include "../BarragePreviewVisuals.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage71PreviewVisualBudgetDefaults,
    "Barrage.Editor.Preview.VisualBudgetDefaultsFourfold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBarrage71PreviewVisualBudgetDefaults::RunTest(const FString&)
{
    // GetDefault reads Game.ini, so asserting 1280 against user-configured 4096
    // is incorrect. Validate the public factory budget contract directly, and
    // ensure actual project overrides are resolved safely and independently.
    TestEqual(TEXT("Native marker default"),UBarragePreviewReportSettings::DefaultMaxPreviewDrawnProjectiles,6144);
    TestEqual(TEXT("Native trail default"),UBarragePreviewReportSettings::DefaultMaxPreviewTrajectoryTrails,1280);
    const FIntPoint Factory = FBarragePreviewVisuals::ResolveDrawBudgets(
        UBarragePreviewReportSettings::DefaultMaxPreviewDrawnProjectiles,
        UBarragePreviewReportSettings::DefaultMaxPreviewTrajectoryTrails);
    TestEqual(TEXT("Factory projectile budget is fourfold"), Factory.X, 6144);
    TestEqual(TEXT("Factory trail budget is fourfold"), Factory.Y, 1280);
    const UBarragePreviewReportSettings* Settings = GetDefault<UBarragePreviewReportSettings>();
    const FIntPoint Project = FBarragePreviewVisuals::ResolveDrawBudgets(
        Settings->MaxPreviewDrawnProjectiles, Settings->MaxPreviewTrajectoryTrails);
    TestTrue(TEXT("Project projectile override resolves safely"), Project.X >= 1);
    TestTrue(TEXT("Project trail override cannot exceed projectile cap"), Project.Y <= Project.X);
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
