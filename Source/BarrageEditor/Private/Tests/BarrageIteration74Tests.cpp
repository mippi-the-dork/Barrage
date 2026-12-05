#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageIntegrationQAPresets.h"
#include "BarragePatternPreviewModel.h"
#include "BarragePlayback.h"
#include "BarragePreviewReportSettings.h"
#include "../BarragePreviewVisuals.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage74
{
constexpr EAutomationTestFlags Flags=EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter;
UBarragePattern* Make(int32 Preset, bool bDestroy=false, float Lifetime=1.5f, float Speed=100.f)
{
    UBarragePattern* Pattern=NewObject<UBarragePattern>(GetTransientPackage());
    UBarrageProjectileProfile* Profile=NewObject<UBarrageProjectileProfile>(Pattern);
    Profile->Speed=Speed;
    Profile->Lifetime=Lifetime;
    Profile->GravityMode=EBarrageGravityMode::None;
    Profile->CollisionMode=bDestroy?EBarrageCollisionMode::Destroy:EBarrageCollisionMode::Disabled;
    Profile->CollisionRadius=5.f;
    Pattern->Projectile=Profile;
    Pattern->Layers=BarrageIntegrationQA::Create(Preset);
    return Pattern;
}
FBarragePreviewTarget Target(bool bEnabled=true, bool bPingPong=false)
{
    FBarragePreviewTarget Target;
    Target.bEnabled=bEnabled;
    Target.bPingPong=bPingPong;
    Target.Center=FVector(0.,400.,0.);
    return Target;
}
bool Preview(FBarragePatternPreviewModel& Model, UBarragePattern* Pattern, bool bTarget=true)
{
    Model.SetTarget(Target(bTarget));
    return Model.Rebuild(Pattern,2048);
}
int32 CountLayer(const FBarragePatternPreviewModel& Preview,int32 Layer)
{
    int32 Count=0;
    for(const auto& Shot:Preview.GetPoints()) if(Shot.LayerIndex==Layer) ++Count;
    return Count;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74DistanceExpiration,
    "Barrage.Compatibility.PreviewRuntimeAll.DistanceExpirationSingleCompletion",Barrage74::Flags)
bool FBarrage74DistanceExpiration::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(10);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Distance+expiration analytic preview compiles"),Barrage74::Preview(Model,Pattern,false))) return false;
    TestEqual(TEXT("Eight source bullets"),Barrage74::CountLayer(Model,0),8);
    TestEqual(TEXT("Two children for each completed gate, NOT each prerequisite"),Barrage74::CountLayer(Model,1),16);
    TestEqual(TEXT("Total predicted shots"),Model.GetCount(),24);
    for(const auto& Shot:Model.GetPoints()) if(Shot.LayerIndex==1)
        TestTrue(TEXT("Gate waits for expiration"),FMath::IsNearlyEqual(Shot.FireTime,1.5,0.001));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74UnreachedDistance,
    "Barrage.Compatibility.PreviewRuntimeAll.UnreachedDistanceSuppressesGate",Barrage74::Flags)
bool FBarrage74UnreachedDistance::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(13);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Negative distance preset compiles"),Barrage74::Preview(Model,Pattern,false))) return false;
    TestEqual(TEXT("Only eight parent bullets remain"),Model.GetCount(),8);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74ImpactDeath,
    "Barrage.Compatibility.PreviewRuntimeAll.ImpactDeathProxySingleCompletion",Barrage74::Flags)
bool FBarrage74ImpactDeath::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(11,true,7.f);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Impact/death preview compiles"),Barrage74::Preview(Model,Pattern))) return false;
    TestEqual(TEXT("One parent and SIX children, not twelve"),Model.GetCount(),7);
    TestEqual(TEXT("Six children in correlated layer"),Barrage74::CountLayer(Model,1),6);
    TestTrue(TEXT("A target proxy hit is estimated"),Model.GetImpactTime(0)>3.0);
    TestFalse(TEXT("Destroy-on-hit proxy removes source marker"),Model.IsAliveAt(0,5.0));
    TestTrue(TEXT("PIE caveat remains visible"),Model.GetMessage().Contains(TEXT("require PIE")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74ThreeEvents,
    "Barrage.Compatibility.PreviewRuntimeAll.DistanceImpactDeathOnlyFour",Barrage74::Flags)
bool FBarrage74ThreeEvents::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(12,true,7.f);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Three-event preview compiles"),Barrage74::Preview(Model,Pattern))) return false;
    TestEqual(TEXT("One parent and FOUR children, never eight"),Model.GetCount(),5);
    const double Impact=Model.GetImpactTime(0);
    if(!TestTrue(TEXT("Target proxy records impact"),Impact>3.0)) return false;
    for(const auto& Shot:Model.GetPoints()) if(Shot.LayerIndex==1)
        TestTrue(TEXT("No emission before final prerequisite"),FMath::IsNearlyEqual(Shot.FireTime,Impact,0.001));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74ImpactNeverReached,
    "Barrage.Compatibility.PreviewRuntimeAll.MissingImpactAndDeathSuppressesGate",Barrage74::Flags)
bool FBarrage74ImpactNeverReached::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(14,true,7.f);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Target miss negative fixture compiles"),Barrage74::Preview(Model,Pattern))) return false;
    TestEqual(TEXT("No correlated children without an actual proxy hit"),Model.GetCount(),1);
    TestTrue(TEXT("No estimated impact"),Model.GetImpactTime(0)<0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74ImpossibleDistance,
    "Barrage.Compatibility.PreviewRuntimeAll.DistanceAfterCollisionCannotComplete",Barrage74::Flags)
bool FBarrage74ImpossibleDistance::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(12,true,7.f);
    Pattern->Layers[1].ActivationBlocks[0].DistanceCm=500.f;
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Long distance gate compiles"),Barrage74::Preview(Model,Pattern))) return false;
    TestTrue(TEXT("Collision occurs before 500 cm"),Model.GetImpactTime(0)>0.0);
    TestEqual(TEXT("Distance after proxy destruction does not manufacture gate completion"),Model.GetCount(),1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74LifetimeBeforeHit,
    "Barrage.Compatibility.PreviewRuntimeAll.ExpirationBeforeHitNoDeath",Barrage74::Flags)
bool FBarrage74LifetimeBeforeHit::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(11,true,1.5f);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Short-lived collision fixture compiles"),Barrage74::Preview(Model,Pattern))) return false;
    TestEqual(TEXT("No children when source expires before target"),Model.GetCount(),1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74EverySecond,
    "Barrage.Compatibility.PreviewRuntimeAll.EveryNthCompletedGate",Barrage74::Flags)
bool FBarrage74EverySecond::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(15);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Filtered gate compiles"),Barrage74::Preview(Model,Pattern,false))) return false;
    TestEqual(TEXT("Eight parents plus 4 completed gates times 2 children"),Model.GetCount(),16);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74NoCollision,
    "Barrage.Compatibility.PreviewRuntimeAll.DisabledCollisionNeverFiresImpact",Barrage74::Flags)
bool FBarrage74NoCollision::RunTest(const FString&)
{
    auto* Pattern=Barrage74::Make(11,false,7.f);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Collision-disabled fixture compiles"),Barrage74::Preview(Model,Pattern))) return false;
    TestEqual(TEXT("Disabled collision never fabricates child emission"),Model.GetCount(),1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74ConfigOverride,
    "Barrage.Editor.Preview.ProjectConfigCanOverrideFourfoldDefaults",Barrage74::Flags)
bool FBarrage74ConfigOverride::RunTest(const FString&)
{
    const UBarragePreviewReportSettings* Project=GetDefault<UBarragePreviewReportSettings>();
    const FIntPoint Resolved=FBarragePreviewVisuals::ResolveDrawBudgets(
        Project->MaxPreviewDrawnProjectiles,Project->MaxPreviewTrajectoryTrails);
    TestTrue(TEXT("Actual project config remains non-destructively resolved"),Resolved.X>=1);
    TestTrue(TEXT("Effective trail count cannot exceed projectile budget"),Resolved.Y<=Resolved.X);
    const FIntPoint Factory=FBarragePreviewVisuals::ResolveDrawBudgets(
        UBarragePreviewReportSettings::DefaultMaxPreviewDrawnProjectiles,
        UBarragePreviewReportSettings::DefaultMaxPreviewTrajectoryTrails);
    TestEqual(TEXT("Factory default preserved"),Factory.Y,1280);
    return true;
}
#endif
