#include "Misc/AutomationTest.h"
#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "BarragePatternPreviewModel.h"
#include "BarrageAssets.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage61ReportFiles,
    "Barrage.Editor.Reporting.DeterministicFilesAndConfiguration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBarrage61ReportFiles::RunTest(const FString&)
{
    UBarragePattern* Pattern = NewObject<UBarragePattern>(GetTransientPackage());
    Pattern->Projectile = NewObject<UBarrageProjectileProfile>(Pattern);
    Pattern->Projectile->Speed = 125.f;
    Pattern->Projectile->Lifetime = 2.f;
    Pattern->InitializeNewPattern();
    Pattern->Layers[0].Name = TEXT("Test Report Layer");
    Pattern->Layers[0].Settings.Count = 1;
    Pattern->Layers[0].FormationBlocks[0].Geometry.Count = 1;
    FBarragePatternPreviewModel Preview;
    TestTrue(TEXT("Preview builds"),Preview.Rebuild(Pattern));
    if (!Preview.IsValid() || Preview.GetCount() == 0) return false;
    const FBarragePreviewReportResult Result = FBarragePreviewReport::Write(Pattern,Preview,1.0,true);
    TestTrue(*Result.Message, Result.bSuccess);
    if (!Result.bSuccess) return false;
    FString Timeline, Config, Summary;
    TestTrue(TEXT("Timeline CSV exists"),FFileHelper::LoadFileToString(Timeline,*FPaths::Combine(Result.Folder,TEXT("ProjectileTimeline.csv"))));
    TestTrue(TEXT("Configuration exists"),FFileHelper::LoadFileToString(Config,*FPaths::Combine(Result.Folder,TEXT("Configuration.txt"))));
    TestTrue(TEXT("Report includes projectile identity"),Timeline.Contains(TEXT("projectile_id")));
    TestTrue(TEXT("Report includes velocity and facing independently"),Timeline.Contains(TEXT("velocity_x_cm_s")) && Timeline.Contains(TEXT("facing_x")));
    TestTrue(TEXT("Report includes layer Block arrays"),Config.Contains(TEXT("Pattern.Layers[0].MotionBlocks.Count")));
    TestTrue(TEXT("Report includes effective projectile defaults"),Config.Contains(TEXT("DefaultProfile.Speed")));
    if (GetDefault<UBarragePreviewReportSettings>()->bGenerateSummary)
    {
        TestTrue(TEXT("Summary exists"),FFileHelper::LoadFileToString(Summary,*FPaths::Combine(Result.Folder,TEXT("Summary.txt"))));
        TestTrue(TEXT("Summary references authored layer"),Summary.Contains(TEXT("Test Report Layer")));
    }
    IFileManager::Get().DeleteDirectory(*Result.Folder,false,true);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage61ReportSettings,
    "Barrage.Editor.Reporting.SettingsAndRowBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBarrage61ReportSettings::RunTest(const FString&)
{
    const UBarragePreviewReportSettings* Settings=GetDefault<UBarragePreviewReportSettings>();
    TestNotNull(TEXT("Settings available"),Settings);
    if (!Settings) return false;
    TestTrue(TEXT("Sample rate positive"),Settings->ReportSampleRateHz>0);
    TestTrue(TEXT("Report row budget positive"),Settings->MaxReportRows>=100);
    TestEqual(TEXT("Settings are plugin-scoped"),Settings->GetCategoryName(),FName(TEXT("Plugins")));
    return true;
}
#endif
