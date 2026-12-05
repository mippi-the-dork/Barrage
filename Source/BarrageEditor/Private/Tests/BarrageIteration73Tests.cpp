#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarragePlayback.h"
#include "BarrageStackPrograms.h"
#include "BarrageIntegrationQAPresets.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage73
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
UBarragePattern* Make(int32 Index)
{
    UBarragePattern* P=NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile=NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed=100.f;
    P->Projectile->Lifetime=1.5f;
    P->Projectile->GravityMode=EBarrageGravityMode::None;
    P->Projectile->CollisionMode=EBarrageCollisionMode::Disabled;
    P->Layers=BarrageIntegrationQA::Create(Index);
    return P;
}
bool Compile(UBarragePattern* P,FBarrageActivePlayback& Playback)
{
    return FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,false,FVector::ZeroVector,Playback);
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73CorrelatedRules,
    "Barrage.Compatibility.RuntimeAll.SameProjectileRuleMask",Barrage73::Flags)
bool FBarrage73CorrelatedRules::RunTest(const FString&)
{
    auto* Pattern=Barrage73::Make(10);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Correlated distance/expiry fixture compiles"),Barrage73::Compile(Pattern,Playback)))return false;
    TestEqual(TEXT("Eight source projectiles"),Playback.Shots.Num(),8);
    if(!TestEqual(TEXT("Two event prerequisites"),Playback.EventLayers.Num(),2))return false;
    for(const auto& Rule:Playback.EventLayers)
    {
        TestEqual(TEXT("Correlated mask requires both events"),Rule.CorrelatedAllMask,uint64(3));
        TestEqual(TEXT("Rules reference the same source"),Rule.SourceLayerIndex,0);
        TestEqual(TEXT("Both rules belong to same invocation"),Rule.InvocationId,0);
        TestEqual(TEXT("Child layer is correctly owned"),Rule.LayerIndex,1);
        TestEqual(TEXT("Each completion produces two children"),Rule.TemplateShots.Num(),2);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73ThreePrerequisites,
    "Barrage.Compatibility.RuntimeAll.ThreePrerequisites",Barrage73::Flags)
bool FBarrage73ThreePrerequisites::RunTest(const FString&)
{
    auto* Pattern=Barrage73::Make(12);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Three runtime prerequisites compile"),Barrage73::Compile(Pattern,Playback)))return false;
    if(!TestEqual(TEXT("Three rules"),Playback.EventLayers.Num(),3))return false;
    for(const auto& Rule:Playback.EventLayers)
    {
        TestEqual(TEXT("Three-bit prerequisite mask"),Rule.CorrelatedAllMask,uint64(7));
        TestEqual(TEXT("One shared gate counter"),Rule.CorrelatedAllOrdinalRule,0);
        TestEqual(TEXT("Four children on completion"),Rule.TemplateShots.Num(),4);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73CorrelationRejected,
    "Barrage.Compatibility.RuntimeAll.RejectMixedSourcesAndScheduled",Barrage73::Flags)
bool FBarrage73CorrelationRejected::RunTest(const FString&)
{
    auto* Pattern=Barrage73::Make(10);
    FBarrageActivePlayback Playback;
    // One source identity is mandatory, including across copies of the template.
    auto* ExtraSource=Pattern->Layers[0].LayerId.IsValid()?Pattern:nullptr;
    if(!TestNotNull(TEXT("Valid source layer"),ExtraSource))return false;
    Pattern->Layers[1].ActivationBlocks[1].SourceLayerId=FGuid::NewGuid();
    TestFalse(TEXT("Unknown source rejected"),Barrage73::Compile(Pattern,Playback));
    Pattern->Layers[1].ActivationBlocks[1].SourceLayerId=Pattern->Layers[0].LayerId;
    FBarragePatternLayer Other = UBarragePattern::CreateDefaultLayer(TEXT("Unrelated Source"));
    Pattern->Layers.Add(Other);
    Pattern->Layers[1].ActivationBlocks[1].SourceLayerId=Other.LayerId;
    TestFalse(TEXT("Two valid but unrelated source layers are rejected"),Barrage73::Compile(Pattern,Playback));
    Pattern->Layers[1].ActivationBlocks[1].SourceLayerId=Pattern->Layers[0].LayerId;
    Pattern->Layers[1].ActivationBlocks[1].Trigger=EBarrageLayerActivation::PatternStart;
    TestFalse(TEXT("Scheduled/runtime mixing rejected"),Barrage73::Compile(Pattern,Playback));
    Pattern->Layers[1].ActivationBlocks[1].Trigger=EBarrageLayerActivation::OnProjectileExpired;
    Pattern->Layers[1].ActivationBlocks.Pop();
    TestFalse(TEXT("Single runtime event is not an ALL gate"),Barrage73::Compile(Pattern,Playback));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73CorrelatedImpactCompiler,
    "Barrage.Compatibility.RuntimeAll.ImpactDeathFixture",Barrage73::Flags)
bool FBarrage73CorrelatedImpactCompiler::RunTest(const FString&)
{
    auto* Pattern=Barrage73::Make(11);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Same-projectile impact and death compiles"),Barrage73::Compile(Pattern,Playback)))return false;
    TestEqual(TEXT("Initial shot only"),Playback.Shots.Num(),1);
    if(!TestEqual(TEXT("Two World prerequisites"),Playback.EventLayers.Num(),2))return false;
    TestEqual(TEXT("Impact rule"),Playback.EventLayers[0].Activation,EBarrageLayerActivation::OnProjectileImpact);
    TestEqual(TEXT("Death rule"),Playback.EventLayers[1].Activation,EBarrageLayerActivation::OnProjectileDeath);
    TestTrue(TEXT("Target-facing source"),Playback.Shots[0].WorldDirection.GetSafeNormal().Equals(FVector(0,1,0),.001));
    return true;
}
#endif
