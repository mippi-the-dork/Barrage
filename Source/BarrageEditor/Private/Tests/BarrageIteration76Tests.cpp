#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarragePlayback.h"
#include "BarrageStackPrograms.h"
#include "BarrageAuthoringAudit.h"
#include "BarragePreviewStatus.h"
#include "BarrageIntegrationQAPresets.h"
#include "BarragePatternPreviewModel.h"
#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage76
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
UBarragePattern* Make(int32 Preset, float Lifetime=1.5f)
{
    UBarragePattern* Pattern=NewObject<UBarragePattern>(GetTransientPackage());
    UBarrageProjectileProfile* Profile=NewObject<UBarrageProjectileProfile>(Pattern);
    Profile->Speed=100.f;
    Profile->Lifetime=Lifetime;
    Profile->GravityMode=EBarrageGravityMode::None;
    Profile->CollisionMode=EBarrageCollisionMode::Disabled;
    Pattern->Projectile=Profile;
    Pattern->Layers=BarrageIntegrationQA::Create(Preset);
    return Pattern;
}
bool Has(UBarragePattern* Pattern,const TCHAR* Code)
{
    return BarrageAuthoringAudit::Inspect(Pattern).ContainsByPredicate([&](const auto& Finding)
    { return Finding.Code == Code; });
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowLong,
    "Barrage.Editor.QA76.WindowPassDetectsSevenSecondProfile", Barrage76::Flags)
bool FBarrage76WindowLong::RunTest(const FString&)
{
    TestTrue(TEXT("Long source life makes a 1.1-second passing fixture impossible"),
        Barrage76::Has(Barrage76::Make(16,7.f), TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowDestroy,
    "Barrage.Editor.QA76.WindowMismatchWarnsEvenWithDestroyCollision", Barrage76::Flags)
bool FBarrage76WindowDestroy::RunTest(const FString&)
{
    auto* P=Barrage76::Make(16,7.f);
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    TestTrue(TEXT("With no target hit, finite window remains impossible"),
        Barrage76::Has(P,TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowShort,
    "Barrage.Editor.QA76.WindowPassAcceptsOnePointFiveSecondProfile", Barrage76::Flags)
bool FBarrage76WindowShort::RunTest(const FString&)
{
    TestFalse(TEXT("Correct passing profile does not warn"),
        Barrage76::Has(Barrage76::Make(16), TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowReject,
    "Barrage.Editor.QA76.IntentionalRejectIsNotWarning", Barrage76::Flags)
bool FBarrage76WindowReject::RunTest(const FString&)
{
    TestFalse(TEXT("An explicit negative fixture should not raise a pass warning"),
        Barrage76::Has(Barrage76::Make(17,7.f), TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowOverride,
    "Barrage.Editor.QA76.WindowChecksSourceLayerProfileOverride", Barrage76::Flags)
bool FBarrage76WindowOverride::RunTest(const FString&)
{
    auto* Pattern=Barrage76::Make(16,7.f);
    auto* Profile=NewObject<UBarrageProjectileProfile>(Pattern);
    Profile->Speed=100.f;
    Profile->Lifetime=1.5f;
    Profile->GravityMode=EBarrageGravityMode::None;
    Profile->CollisionMode=EBarrageCollisionMode::Disabled;
    Pattern->Layers[0].Projectile=Profile;
    TestFalse(TEXT("Source override resolves mismatch"),
        Barrage76::Has(Pattern,TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowNonlinear,
    "Barrage.Editor.QA76.WindowDoesNotInventCurvedTiming", Barrage76::Flags)
bool FBarrage76WindowNonlinear::RunTest(const FString&)
{
    auto* Pattern=Barrage76::Make(16,7.f);
    Pattern->Layers[0].MotionBlocks[0].Movement=EBarrageMovementMode::Curved;
    TestFalse(TEXT("No unsupported straight-line claims"),
        Barrage76::Has(Pattern,TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    TestEqual(TEXT("Unknown timing omitted"),BarrageAuthoringAudit::TimingEvidence(Pattern).Num(),0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowEvidence,
    "Barrage.Editor.QA76.WindowEvidenceAcceptAndReject", Barrage76::Flags)
bool FBarrage76WindowEvidence::RunTest(const FString&)
{
    const auto Good=BarrageAuthoringAudit::TimingEvidence(Barrage76::Make(16));
    const auto Bad=BarrageAuthoringAudit::TimingEvidence(Barrage76::Make(16,7.f));
    if(!TestEqual(TEXT("One predicted good gate"),Good.Num(),1) ||
       !TestEqual(TEXT("One predicted bad gate"),Bad.Num(),1)) return false;
    TestTrue(TEXT("Good has known 0.5s distance"),Good[0].Contains(TEXT("0.50s")));
    TestTrue(TEXT("Good has known 1.5s expiry"),Good[0].Contains(TEXT("1.50s")));
    TestTrue(TEXT("Good acceptance"),Good[0].Contains(TEXT("ACCEPT")));
    TestTrue(TEXT("Bad rejection"),Bad[0].Contains(TEXT("REJECT")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowUnbounded,
    "Barrage.Editor.QA76.UnboundedGateDoesNotWarnWindow", Barrage76::Flags)
bool FBarrage76WindowUnbounded::RunTest(const FString&)
{
    auto* Pattern=Barrage76::Make(16,7.f);
    Pattern->Layers[1].MaxCorrelationWindowSeconds=0.0f;
    TestFalse(TEXT("Unbounded gate never too short"),
        Barrage76::Has(Pattern,TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    const auto Evidence=BarrageAuthoringAudit::TimingEvidence(Pattern);
    TestTrue(TEXT("Unbounded timing remains visible"),Evidence.Num()==1 && Evidence[0].Contains(TEXT("unlimited")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76StatusCompact,
    "Barrage.Editor.QA76.ViewportStatusBounded", Barrage76::Flags)
bool FBarrage76StatusCompact::RunTest(const FString&)
{
    const FString Compact=BarragePreviewStatus::Compact(8,24,1,true,0,true);
    TestTrue(TEXT("Shows counts"),Compact.Contains(TEXT("8 / 24")));
    TestTrue(TEXT("Shows warning count"),Compact.Contains(TEXT("1 QA warning")));
    TestTrue(TEXT("Shows estimated collision count"),Compact.Contains(TEXT("0 target hits (estimated)")));
    TestTrue(TEXT("Fixed compact status is under 100 characters"),Compact.Len()<100);
    TestFalse(TEXT("Long warning text never placed in compact status"),Compact.Contains(TEXT("CORRELATION_WINDOW")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76StatusDetails,
    "Barrage.Editor.QA76.ViewportDetailsPreserveAllWarnings", Barrage76::Flags)
bool FBarrage76StatusDetails::RunTest(const FString&)
{
    TArray<FString> Warnings={TEXT("WARNING layer=1 code=FIRST: long warning"),TEXT("WARNING layer=2 code=SECOND: another warning")};
    const TArray<FString> Timing={TEXT("Layer 1 predicted REJECT")};
    const FString Details=BarragePreviewStatus::Details(TEXT("8 / 24 emitted"),TEXT("world collision is approximate"),Warnings,Timing);
    TestTrue(TEXT("First warning preserved"),Details.Contains(TEXT("FIRST")));
    TestTrue(TEXT("Second warning preserved"),Details.Contains(TEXT("SECOND")));
    TestTrue(TEXT("Timing evidence preserved"),Details.Contains(TEXT("predicted REJECT")));
    TestTrue(TEXT("Preview provenance preserved"),Details.Contains(TEXT("world collision is approximate")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WindowReport,
    "Barrage.Editor.QA76.WindowEvidenceIncludedInBothExports", Barrage76::Flags)
bool FBarrage76WindowReport::RunTest(const FString&)
{
    UBarragePattern* Pattern=Barrage76::Make(16,7.f);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Preview compiles"),Model.Rebuild(Pattern,128)))return false;
    auto* Settings=GetMutableDefault<UBarragePreviewReportSettings>();
    const bool Previous=Settings->bGenerateSummary;
    const int32 PreviousRows=Settings->MaxReportRows;
    Settings->bGenerateSummary=true;
    Settings->MaxReportRows=FMath::Max(10000,PreviousRows);
    const auto Export=FBarragePreviewReport::Write(Pattern,Model,1.0,false);
    Settings->bGenerateSummary=Previous;
    Settings->MaxReportRows=PreviousRows;
    if(!TestTrue(TEXT("Report written"),Export.bSuccess))return false;
    FString Summary,Configuration;
    const bool bSummary=FFileHelper::LoadFileToString(Summary,*FPaths::Combine(Export.Folder,TEXT("Summary.txt")));
    const bool bConfig=FFileHelper::LoadFileToString(Configuration,*FPaths::Combine(Export.Folder,TEXT("Configuration.txt")));
    TestTrue(TEXT("Summary exists"),bSummary);
    TestTrue(TEXT("Configuration exists"),bConfig);
    TestTrue(TEXT("Warning in summary"),Summary.Contains(TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    TestTrue(TEXT("Warning in config"),Configuration.Contains(TEXT("CORRELATION_WINDOW_TOO_SHORT")));
    TestTrue(TEXT("Timing in summary"),Summary.Contains(TEXT("predicted REJECT")));
    TestTrue(TEXT("Timing in config"),Configuration.Contains(TEXT("predicted REJECT")));
    IFileManager::Get().DeleteDirectory(*Export.Folder,false,true);
    return true;
}

namespace Barrage76
{
UBarragePattern* InvocationPattern(int32 Preset)
{
    UBarragePattern* P=Make(Preset,7.f);
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    P->Projectile->CollisionRadius=5.f;
    P->Projectile->CollisionChannel=ECC_Visibility;
    return P;
}
int32 CountLayer(const FBarragePatternPreviewModel& Preview,int32 Index)
{
    int32 Count=0;
    for (const auto& Shot:Preview.GetPoints()) if (Shot.LayerIndex==Index) ++Count;
    return Count;
}
bool PreviewInvocation(FBarragePatternPreviewModel& Preview,UBarragePattern* Pattern)
{
    FBarragePreviewTarget Target;
    Target.bEnabled=true;
    Target.bPingPong=false;
    Target.Center=FVector(0.0,400.0,0.0);
    Preview.SetTarget(Target);
    return Preview.Rebuild(Pattern,1024);
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76InvocationCompiler,
    "Barrage.Compatibility.InvocationAll.CompiledScopeAndInvocationIsolation",Barrage76::Flags)
bool FBarrage76InvocationCompiler::RunTest(const FString&)
{
    auto* P=Barrage76::InvocationPattern(18);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Invocation scope compiles"),FBarragePatternCompiler::CompilePattern(
        P,FTransform::Identity,false,FVector::ZeroVector,Playback)))return false;
    if(!TestEqual(TEXT("Two rules in one gate"),Playback.EventLayers.Num(),2))return false;
    for (const auto& Rule:Playback.EventLayers)
    {
        TestEqual(TEXT("Scope carried through compilation"),Rule.CorrelationScope,EBarrageCorrelationScope::SourceInvocation);
        TestEqual(TEXT("All bits shared"),Rule.CorrelatedAllMask,uint64(3));
        TestEqual(TEXT("Invocation identity preserved"),Rule.InvocationId,0);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76InvocationPreviewPass,
    "Barrage.Compatibility.InvocationAll.PreviewMixedProjectilePass",Barrage76::Flags)
bool FBarrage76InvocationPreviewPass::RunTest(const FString&)
{
    auto* P=Barrage76::InvocationPattern(18);
    FBarragePatternPreviewModel Preview;
    if(!TestTrue(TEXT("Proxy preview compiles"),Barrage76::PreviewInvocation(Preview,P)))return false;
    TestEqual(TEXT("Two distinct parent projectiles"),Barrage76::CountLayer(Preview,0),2);
    TestEqual(TEXT("One aggregate gate emits four children"),Barrage76::CountLayer(Preview,1),4);
    for (const auto& Shot:Preview.GetPoints()) if (Shot.LayerIndex==1)
        TestTrue(TEXT("Child at final source expiration"),FMath::IsNearlyEqual(Shot.FireTime,7.0,0.02));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76InvocationPreviewWindow,
    "Barrage.Compatibility.InvocationAll.PreviewRejectsShortWindow",Barrage76::Flags)
bool FBarrage76InvocationPreviewWindow::RunTest(const FString&)
{
    auto* P=Barrage76::InvocationPattern(19);
    FBarragePatternPreviewModel Preview;
    if(!TestTrue(TEXT("Proxy preview compiles"),Barrage76::PreviewInvocation(Preview,P)))return false;
    TestEqual(TEXT("Short window prevents children"),Barrage76::CountLayer(Preview,1),0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76InvocationPreviewLegacy,
    "Barrage.Compatibility.InvocationAll.SameProjectileStillRejectsSplitEvents",Barrage76::Flags)
bool FBarrage76InvocationPreviewLegacy::RunTest(const FString&)
{
    auto* P=Barrage76::InvocationPattern(20);
    FBarragePatternPreviewModel Preview;
    if(!TestTrue(TEXT("Proxy preview compiles"),Barrage76::PreviewInvocation(Preview,P)))return false;
    TestEqual(TEXT("No projectile individually satisfies both"),Barrage76::CountLayer(Preview,1),0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76InvocationScopeMisuse,
    "Barrage.Compatibility.InvocationAll.RejectsNonRuntimeAll",Barrage76::Flags)
bool FBarrage76InvocationScopeMisuse::RunTest(const FString&)
{
    auto* P=Barrage76::InvocationPattern(18);
    FString Error;
    P->Layers[1].ActivationCombination=EBarrageActivationCombination::Any;
    TestFalse(TEXT("ANY must not accept invocation scope"),FBarrageStackPrograms::ValidateActivation(P->Layers[1],&Error));
    P->Layers[1].ActivationCombination=EBarrageActivationCombination::All;
    P->Layers[1].ActivationBlocks[0].Trigger=EBarrageLayerActivation::PatternStart;
    TestFalse(TEXT("Mixed scheduled/runtime gate remains invalid"),FBarrageStackPrograms::ValidateActivation(P->Layers[1],&Error));
    return true;
}
#endif
