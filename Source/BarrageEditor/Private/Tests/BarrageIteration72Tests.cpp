#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarragePlayback.h"
#include "BarrageIntegrationQAPresets.h"
#include "BarragePatternPreviewModel.h"
#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage72
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
UBarragePattern* Make(int32 Index)
{
    UBarragePattern* Pattern=NewObject<UBarragePattern>(GetTransientPackage());
    Pattern->Projectile=NewObject<UBarrageProjectileProfile>(Pattern);
    Pattern->Projectile->Speed=100.f;
    Pattern->Projectile->Lifetime=1.5f;
    Pattern->Projectile->GravityMode=EBarrageGravityMode::None;
    Pattern->Projectile->CollisionMode=EBarrageCollisionMode::Disabled;
    Pattern->Layers=BarrageIntegrationQA::Create(Index);
    return Pattern;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage72ChurnCompiler,
    "Barrage.IntegrationQA.ShortLifeChurnSchedule",Barrage72::Flags)
bool FBarrage72ChurnCompiler::RunTest(const FString&)
{
    UBarragePattern* Pattern=Barrage72::Make(8);
    FBarrageActivePlayback Playback;
    if (!TestTrue(TEXT("Churn pattern compiles"),FBarragePatternCompiler::CompilePattern(Pattern,FTransform::Identity,false,FVector::ZeroVector,Playback)))return false;
    TestEqual(TEXT("2048 total emitted shots"),Playback.Shots.Num(),2048);
    int32 Counts[3]={0,0,0};
    for(const auto& Shot:Playback.Shots)
    {
        if(!TestTrue(TEXT("Three valid source layers"),Shot.LayerIndex>=0&&Shot.LayerIndex<3))return false;
        ++Counts[Shot.LayerIndex];
        TestTrue(TEXT("Wave firing time"),FMath::IsNearlyEqual(Shot.FireTime,double(Shot.LayerIndex)*.75,.001));
    }
    TestEqual(TEXT("First wave"),Counts[0],512);
    TestEqual(TEXT("Second wave"),Counts[1],512);
    TestEqual(TEXT("Third wave"),Counts[2],1024);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage72SeparatedCompiler,
    "Barrage.IntegrationQA.ShortLifeSeparatedWaveSchedule",Barrage72::Flags)
bool FBarrage72SeparatedCompiler::RunTest(const FString&)
{
    UBarragePattern* Pattern=Barrage72::Make(9);
    FBarrageActivePlayback Playback;
    if (!TestTrue(TEXT("Separated-peak pattern compiles"),FBarragePatternCompiler::CompilePattern(Pattern,FTransform::Identity,false,FVector::ZeroVector,Playback)))return false;
    TestEqual(TEXT("3072 total shots"),Playback.Shots.Num(),3072);
    int32 Counts[3]={0,0,0};
    for(const auto& Shot:Playback.Shots)
    {
        if(!TestTrue(TEXT("Valid wave layer"),Shot.LayerIndex>=0&&Shot.LayerIndex<3))return false;
        ++Counts[Shot.LayerIndex];
        TestTrue(TEXT("1.5 second separated wave"),FMath::IsNearlyEqual(Shot.FireTime,double(Shot.LayerIndex)*1.5,.001));
    }
    for(int32 I=0;I<3;++I)TestEqual(TEXT("1024 shots per wave"),Counts[I],1024);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage72ShortLifePreview,
    "Barrage.Editor.Preview.ShortLifeDensePresets",Barrage72::Flags)
bool FBarrage72ShortLifePreview::RunTest(const FString&)
{
    for(int32 Index=8;Index<=9;++Index)
    {
        UBarragePattern* Pattern=Barrage72::Make(Index);
        FBarragePatternPreviewModel Model;
        if(!TestTrue(TEXT("Short-life preview builds"),Model.Rebuild(Pattern)))return false;
        TestEqual(TEXT("Full scheduled count retained"),Model.GetCount(),Index==8?2048:3072);
        TestFalse(TEXT("No truncated authoring"),Model.IsTruncated());
        TestEqual(TEXT("Prior QA presets do not alter lifetime"),Pattern->Projectile->Lifetime,1.5f);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage72EventOnlyReport,
    "Barrage.Editor.Reporting.EventOnlyDenseExactEmissions",Barrage72::Flags)
bool FBarrage72EventOnlyReport::RunTest(const FString&)
{
    UBarragePattern* Pattern=Barrage72::Make(8);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Churn preview valid"),Model.Rebuild(Pattern)))return false;
    UBarragePreviewReportSettings* Settings=GetMutableDefault<UBarragePreviewReportSettings>();
    TGuardValue<bool> OnlyEvents(Settings->bEventRowsOnly,true);
    TGuardValue<bool> IncludeSpawn(Settings->bIncludeExactEmissionEvents,true);
    const FBarragePreviewReportResult Result=FBarragePreviewReport::Write(Pattern,Model,3.0,true);
    if(!TestTrue(TEXT("Dense event-only report written"),Result.bSuccess))return false;
    TestEqual(TEXT("One event row per emitted projectile"),Result.Rows,int64(2048));
    TestEqual(TEXT("No periodic sample grids"),Result.Samples,0);
    FString Csv,Configuration;
    TestTrue(TEXT("CSV available"),FFileHelper::LoadFileToString(Csv,*FPaths::Combine(Result.Folder,TEXT("ProjectileTimeline.csv"))));
    TestTrue(TEXT("Configuration available"),FFileHelper::LoadFileToString(Configuration,*FPaths::Combine(Result.Folder,TEXT("Configuration.txt"))));
    TestTrue(TEXT("CSV retains exact spawn rows"),Csv.Contains(TEXT(",spawn,")));
    TestFalse(TEXT("CSV has no sampled rows"),Csv.Contains(TEXT(",sample,")));
    TestTrue(TEXT("Config records the event-only setting"),Configuration.Contains(TEXT("ReportEventsOnly = true")));
    if (Settings->bGenerateSummary)
    {
        FString Summary;
        TestTrue(TEXT("Event-only summary readable"),FFileHelper::LoadFileToString(Summary,*FPaths::Combine(Result.Folder,TEXT("Summary.txt"))));
        TestTrue(TEXT("Unsampled peak is explicitly N/A, not zero"),Summary.Contains(TEXT("PeakActiveAtSampleTimes = N/A")));
    }
    IFileManager::Get().DeleteDirectory(*Result.Folder,false,true);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage72LifetimeAwareReport,
    "Barrage.Editor.Reporting.ShortLifeBudgetPreservesFullRate",Barrage72::Flags)
bool FBarrage72LifetimeAwareReport::RunTest(const FString&)
{
    UBarragePattern* Pattern=Barrage72::Make(8);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Churn preview builds"),Model.Rebuild(Pattern)))return false;
    UBarragePreviewReportSettings* Settings=GetMutableDefault<UBarragePreviewReportSettings>();
    TGuardValue<bool> OnlyEvents(Settings->bEventRowsOnly,false);
    TGuardValue<bool> IncludeSpawns(Settings->bIncludeExactEmissionEvents,true);
    TGuardValue<int32> RowBudget(Settings->MaxReportRows,300000);
    TGuardValue<int32> Rate(Settings->ReportSampleRateHz,60);
    // Actual rows: ~184k rather than ~370k if all 2048 shots were
    // incorrectly assumed to live throughout the full 3-second capture.
    const FBarragePreviewReportResult Result=FBarragePreviewReport::Write(Pattern,Model,3.0,true);
    if(!TestTrue(TEXT("Lifetime budget report produced"),Result.bSuccess))return false;
    FString Config,Summary;
    TestTrue(TEXT("Config readable"),FFileHelper::LoadFileToString(Config,*FPaths::Combine(Result.Folder,TEXT("Configuration.txt"))));
    TestTrue(TEXT("Full 60 Hz sample stride maintained"),Config.Contains(TEXT("EffectiveSampleStride = 1")));
    TestTrue(TEXT("Rows within budget"),Result.Rows<=300000);
    if (Settings->bGenerateSummary && FFileHelper::LoadFileToString(Summary,*FPaths::Combine(Result.Folder,TEXT("Summary.txt"))))
        TestFalse(TEXT("No avoidable sample downsampling"),Summary.Contains(TEXT("Warning: output time samples were downsampled")));
    IFileManager::Get().DeleteDirectory(*Result.Folder,false,true);
    return true;
}
#endif
