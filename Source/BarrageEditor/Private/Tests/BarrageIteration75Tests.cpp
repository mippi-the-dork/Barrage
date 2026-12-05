#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"
#include "BarragePlayback.h"
#include "BarragePatternPreviewModel.h"
#include "BarrageIntegrationQAPresets.h"
#include "BarrageAuthoringAudit.h"
#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage75
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
UBarragePattern* Make(int32 Preset, float Lifetime=1.5f, float Speed=100.f,
    EBarrageCollisionMode Collision=EBarrageCollisionMode::Disabled)
{
    auto* P=NewObject<UBarragePattern>(GetTransientPackage());
    auto* Profile=NewObject<UBarrageProjectileProfile>(P);
    Profile->Speed=Speed;
    Profile->Lifetime=Lifetime;
    Profile->GravityMode=EBarrageGravityMode::None;
    Profile->CollisionMode=Collision;
    Profile->CollisionRadius=5.f;
    P->Projectile=Profile;
    P->Layers=BarrageIntegrationQA::Create(Preset);
    return P;
}
int32 Count(const FBarragePatternPreviewModel& Model, int32 Layer)
{
    int32 Result=0;
    for(const auto& Shot:Model.GetPoints()) if(Shot.LayerIndex==Layer)++Result;
    return Result;
}
bool Has(const TArray<BarrageAuthoringAudit::FFinding>& Findings, const TCHAR* Code)
{
    return Findings.ContainsByPredicate([&](const auto& F){return F.Code==Code;});
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WindowAccept,
    "Barrage.Compatibility.RuntimeWindow.PreviewAccepts1p1Seconds",Barrage75::Flags)
bool FBarrage75WindowAccept::RunTest(const FString&)
{
    auto* P=Barrage75::Make(16);
    FBarragePatternPreviewModel M;
    if (!TestTrue(TEXT("Windowed pattern compiles"),M.Rebuild(P,100)))return false;
    TestEqual(TEXT("All eight source projectiles"),Barrage75::Count(M,0),8);
    TestEqual(TEXT("Window accepts 1-second separation"),Barrage75::Count(M,1),16);
    for(const auto& Shot:M.GetPoints()) if(Shot.LayerIndex==1)
        TestTrue(TEXT("All children on expiry"),FMath::IsNearlyEqual(Shot.FireTime,1.5,0.002));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WindowReject,
    "Barrage.Compatibility.RuntimeWindow.PreviewRejects0p8Seconds",Barrage75::Flags)
bool FBarrage75WindowReject::RunTest(const FString&)
{
    auto* P=Barrage75::Make(17);
    FBarragePatternPreviewModel M;
    if (!TestTrue(TEXT("Short window pattern compiles"),M.Rebuild(P,100)))return false;
    TestEqual(TEXT("Only eight parents"),M.GetCount(),8);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WindowZero,
    "Barrage.Compatibility.RuntimeWindow.ZeroPreservesUnbounded",Barrage75::Flags)
bool FBarrage75WindowZero::RunTest(const FString&)
{
    auto* P=Barrage75::Make(17);
    P->Layers[1].MaxCorrelationWindowSeconds=0.0f;
    FBarragePatternPreviewModel M;
    if (!TestTrue(TEXT("Zero disables window"),M.Rebuild(P,100)))return false;
    TestEqual(TEXT("Legacy unlimited runtime ALL emits sixteen children"),Barrage75::Count(M,1),16);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WindowCompiler,
    "Barrage.Compatibility.RuntimeWindow.CompiledRuleWindowOwnership",Barrage75::Flags)
bool FBarrage75WindowCompiler::RunTest(const FString&)
{
    auto* P=Barrage75::Make(16);
    FBarrageActivePlayback Output;
    if (!TestTrue(TEXT("Native compiler accepts window"),FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,false,FVector::ZeroVector,Output)))return false;
    if (!TestEqual(TEXT("Two event rules"),Output.EventLayers.Num(),2))return false;
    for(const auto& Rule:Output.EventLayers)
    {
        TestEqual(TEXT("Both rules share mask"),Rule.CorrelatedAllMask,uint64(3));
        TestEqual(TEXT("Both rules use same window"),Rule.MaxCorrelationWindowSeconds,1.1f);
        TestEqual(TEXT("Both rules share invocation"),Rule.InvocationId,0);
        TestEqual(TEXT("Both use one ordinal"),Rule.CorrelatedAllOrdinalRule,0);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WindowInvalid,
    "Barrage.Compatibility.RuntimeWindow.RejectInvalidValues",Barrage75::Flags)
bool FBarrage75WindowInvalid::RunTest(const FString&)
{
    auto* P=Barrage75::Make(16);
    FString Error;
    P->Layers[1].MaxCorrelationWindowSeconds=-1.f;
    TestFalse(TEXT("Negative rejected"),FBarrageStackPrograms::ValidateActivation(P->Layers[1],&Error));
    P->Layers[1].MaxCorrelationWindowSeconds=90000.f;
    TestFalse(TEXT("Over 24 hours rejected"),FBarrageStackPrograms::ValidateActivation(P->Layers[1],&Error));
    P->Layers[1].MaxCorrelationWindowSeconds=std::numeric_limits<float>::quiet_NaN();
    TestFalse(TEXT("Nonfinite rejected"),FBarrageStackPrograms::ValidateActivation(P->Layers[1],&Error));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WindowMisuse,
    "Barrage.Compatibility.RuntimeWindow.RejectAnyAndScheduled",Barrage75::Flags)
bool FBarrage75WindowMisuse::RunTest(const FString&)
{
    auto* P=Barrage75::Make(16);
    FString Error;
    P->Layers[1].ActivationCombination=EBarrageActivationCombination::Any;
    TestFalse(TEXT("ANY may not declare a correlation window"),FBarrageStackPrograms::ValidateActivation(P->Layers[1],&Error));
    P->Layers[1].ActivationCombination=EBarrageActivationCombination::All;
    P->Layers[1].ActivationBlocks[0].Trigger=EBarrageLayerActivation::PatternStart;
    TestFalse(TEXT("Scheduled / runtime mix rejected"),FBarrageStackPrograms::ValidateActivation(P->Layers[1],&Error));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditMisprofile,
    "Barrage.Editor.QA75.NegativeFixtureDetectsSevenSecondProfile",Barrage75::Flags)
bool FBarrage75AuditMisprofile::RunTest(const FString&)
{
    auto* P=Barrage75::Make(13,7.f);
    TestTrue(TEXT("Seven-second profile makes negative fixture reachable"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("NEGATIVE_FIXTURE_REACHABLE")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditCorrectProfile,
    "Barrage.Editor.QA75.NegativeFixtureAcceptsShortLife",Barrage75::Flags)
bool FBarrage75AuditCorrectProfile::RunTest(const FString&)
{
    auto* P=Barrage75::Make(13,1.5f);
    TestFalse(TEXT("1.5-second profile keeps 500cm unreachable"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("NEGATIVE_FIXTURE_REACHABLE")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditPositiveImpossible,
    "Barrage.Editor.QA75.PositiveFixtureDetectsUnreachableDistance",Barrage75::Flags)
bool FBarrage75AuditPositiveImpossible::RunTest(const FString&)
{
    auto* P=Barrage75::Make(10,0.25f);
    TestTrue(TEXT("50 cm cannot be reached before 0.25s expiry at 100 cm/s"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("DISTANCE_UNREACHABLE")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditImpact,
    "Barrage.Editor.QA75.ImpactRequiresEnabledCollision",Barrage75::Flags)
bool FBarrage75AuditImpact::RunTest(const FString&)
{
    auto* P=Barrage75::Make(11,7.f);
    TestTrue(TEXT("Disabled collision warning"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("IMPACT_COLLISION_DISABLED")));
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    TestFalse(TEXT("Destroy-enabled source has no disabled-collision warning"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("IMPACT_COLLISION_DISABLED")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditImpactDeath,
    "Barrage.Editor.QA75.ImpactAndDeathRequireDestruction",Barrage75::Flags)
bool FBarrage75AuditImpactDeath::RunTest(const FString&)
{
    auto* P=Barrage75::Make(11,7.f,100.f,EBarrageCollisionMode::Bounce);
    TestTrue(TEXT("Bounce does not guarantee death"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("IMPACT_DEATH_REQUIRES_DESTRUCTION")));
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    TestFalse(TEXT("Destroy permits impact + death"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("IMPACT_DEATH_REQUIRES_DESTRUCTION")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditOverride,
    "Barrage.Editor.QA75.SourceOverrideBeatsPatternDefault",Barrage75::Flags)
bool FBarrage75AuditOverride::RunTest(const FString&)
{
    auto* P=Barrage75::Make(13,7.f);
    auto* ChildOverride=NewObject<UBarrageProjectileProfile>(P);
    ChildOverride->Speed=100.f;
    ChildOverride->Lifetime=1.5f;
    ChildOverride->GravityMode=EBarrageGravityMode::None;
    P->Layers[0].Projectile=ChildOverride;
    TestFalse(TEXT("Audit uses source layer override, not 7s default"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("NEGATIVE_FIXTURE_REACHABLE")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditNonlinear,
    "Barrage.Editor.QA75.CurvedMotionDoesNotClaimLinearReachability",Barrage75::Flags)
bool FBarrage75AuditNonlinear::RunTest(const FString&)
{
    auto* P=Barrage75::Make(13,7.f);
    P->Layers[0].MotionBlocks[0].Movement=EBarrageMovementMode::Curved;
    TestFalse(TEXT("Conservative audit does not claim reachability on curved path"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("NEGATIVE_FIXTURE_REACHABLE")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditCollisionOffOverride,
    "Barrage.Editor.QA75.CollisionSourceOverride",Barrage75::Flags)
bool FBarrage75AuditCollisionOffOverride::RunTest(const FString&)
{
    auto* P=Barrage75::Make(11,7.f,100.f,EBarrageCollisionMode::Destroy);
    auto* SourceOverride=NewObject<UBarrageProjectileProfile>(P);
    SourceOverride->Speed=100.f;
    SourceOverride->Lifetime=7.f;
    SourceOverride->CollisionMode=EBarrageCollisionMode::Disabled;
    P->Layers[0].Projectile=SourceOverride;
    TestTrue(TEXT("Source override with disabled collision is diagnosed"),
        Barrage75::Has(BarrageAuthoringAudit::Inspect(P),TEXT("IMPACT_COLLISION_DISABLED")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75AuditReportEvidence,
    "Barrage.Editor.QA75.AuditIncludedInBothReportFiles",Barrage75::Flags)
bool FBarrage75AuditReportEvidence::RunTest(const FString&)
{
    auto* P=Barrage75::Make(13,7.f);
    FBarragePatternPreviewModel Model;
    if (!TestTrue(TEXT("Preview compiles despite QA profile mismatch"),Model.Rebuild(P,128)))return false;
    auto* Settings=GetMutableDefault<UBarragePreviewReportSettings>();
    const bool PreviousSummary=Settings->bGenerateSummary;
    const int32 PreviousRows=Settings->MaxReportRows;
    Settings->bGenerateSummary=true;
    Settings->MaxReportRows=FMath::Max(10000,PreviousRows);
    const auto Export=FBarragePreviewReport::Write(P,Model,1.0,false);
    Settings->bGenerateSummary=PreviousSummary;
    Settings->MaxReportRows=PreviousRows;
    if(!TestTrue(TEXT("Report written"),Export.bSuccess)) return false;
    FString Summary, Configuration;
    const bool bSummary=FFileHelper::LoadFileToString(Summary, *FPaths::Combine(Export.Folder,TEXT("Summary.txt")));
    const bool bConfig=FFileHelper::LoadFileToString(Configuration, *FPaths::Combine(Export.Folder,TEXT("Configuration.txt")));
    TestTrue(TEXT("Summary written"),bSummary);
    TestTrue(TEXT("Configuration written"),bConfig);
    TestTrue(TEXT("Summary contains explicit warning code"),Summary.Contains(TEXT("NEGATIVE_FIXTURE_REACHABLE")));
    TestTrue(TEXT("Configuration contains warning evidence"),Configuration.Contains(TEXT("NEGATIVE_FIXTURE_REACHABLE")));
    IFileManager::Get().DeleteDirectory(*Export.Folder,false,true);
    return true;
}
#endif
