#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarragePatternPreviewModel.h"
#include "BarrageStackPrograms.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage58
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
static UBarragePattern* MakePattern()
{
    UBarragePattern* P = NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile = NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed = 100.f;
    P->Projectile->Lifetime = 5.f;
    P->Projectile->GravityMode = EBarrageGravityMode::None;
    P->InitializeNewPattern();
    P->Layers[0].Settings.Count = 1;
    return P;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage58StationaryPreviewFacing,
    "Barrage.Editor.Preview.StationaryTrackerFacingWithoutTranslation", Barrage58::Flags)
bool FBarrage58StationaryPreviewFacing::RunTest(const FString&)
{
    UBarragePattern* P = Barrage58::MakePattern();
    FBarrageMotionBlock Hold;
    Hold.BlockId = FGuid::NewGuid();
    Hold.Kind = EBarrageMotionBlockKind::Movement;
    Hold.Movement = EBarrageMovementMode::Stationary;
    FBarrageMotionBlock Tracker;
    Tracker.BlockId = FGuid::NewGuid();
    Tracker.Kind = EBarrageMotionBlockKind::Tracker;
    Tracker.TrackerTurnRateDegrees = 45.f;
    P->Layers[0].MotionBlocks = {Hold, Tracker};
    FBarragePatternPreviewModel Preview;
    FBarragePreviewTarget Target;
    Target.bEnabled = true;
    Target.bPingPong = false;
    Target.Center = FVector(0, 1000, 0);
    Target.SpeedCmPerSecond = 0.f;
    Target.HalfRangeCm = 0.f;
    Preview.SetTarget(Target);
    if (!TestTrue(TEXT("Stationary aim preview builds"), Preview.Rebuild(P)) ||
        !TestTrue(TEXT("One emitted shot"), Preview.GetCount() > 0)) return false;
    const FVector Start = Preview.EvaluatePosition(0, 0.0);
    const FVector End = Preview.EvaluatePosition(0, 1.0);
    TestTrue(TEXT("Stationary preview does not translate"), Start.Equals(End, .001));
    const FVector Initial = Preview.EvaluateFacing(0, 0.0);
    const FVector Facing = Preview.EvaluateFacing(0, 1.0);
    TestTrue(TEXT("Preview facing is finite and normalized"), !Facing.ContainsNaN() && FMath::IsNearlyEqual(Facing.Size(), 1.0, .01));
    TestTrue(TEXT("Stationary preview facing turns toward target"), FVector::DotProduct(Facing, (Target.Center - Start).GetSafeNormal()) >
        FVector::DotProduct(Initial, (Target.Center - Start).GetSafeNormal()) + .01);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage58DirectionalPreviewFlight,
    "Barrage.Editor.Preview.MovingProjectileFacingFollowsTravel", Barrage58::Flags)
bool FBarrage58DirectionalPreviewFlight::RunTest(const FString&)
{
    UBarragePattern* P = Barrage58::MakePattern();
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Moving preview builds"), Preview.Rebuild(P)) ||
        !TestTrue(TEXT("Moving shot exists"), Preview.GetCount() > 0)) return false;
    const FVector A = Preview.EvaluatePosition(0, .5);
    const FVector B = Preview.EvaluatePosition(0, .51);
    const FVector Facing = Preview.EvaluateFacing(0, .51);
    const FVector Travel = (B - A).GetSafeNormal();
    TestTrue(TEXT("Moving preview samples a nonzero trajectory"), !Travel.IsNearlyZero());
    TestTrue(TEXT("Moving preview faces along travel"), FVector::DotProduct(Facing, Travel) > .99);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage58GroupReentryGuard,
    "Barrage.Blocks.Motion.GroupOrbitReentryStillRequiresSharedOwnership", Barrage58::Flags)
bool FBarrage58GroupReentryGuard::RunTest(const FString&)
{
    // Do not inadvertently allow a later Group Orbit before deterministic shared
    // membership and center selection are implemented in both runtime and preview.
    FBarragePatternLayer Layer;
    FBarrageMotionBlock Profile;
    Profile.BlockId = FGuid::NewGuid();
    Profile.Movement = EBarrageMovementMode::Profile;
    FBarrageMotionBlock Boundary;
    Boundary.BlockId = FGuid::NewGuid();
    Boundary.Kind = EBarrageMotionBlockKind::Transition;
    Boundary.TransitionAgeSeconds = 1.f;
    FBarrageMotionBlock Group;
    Group.BlockId = FGuid::NewGuid();
    Group.Movement = EBarrageMovementMode::GroupOrbit;
    Layer.MotionBlocks = {Profile, Boundary, Group};
    FBarrageMotionProgram Program;
    TestTrue(TEXT("Later Group Orbit now has shared invocation ownership"),
        FBarrageStackPrograms::CompileMotion(Layer, Program));
    TestTrue(TEXT("Second Movement is a shared Group Orbit"),Program.NumPhases==2 && Program.Phases[1].bGroupOrbit);
    Layer.MotionBlocks[1].TransitionCondition=EBarrageMotionTransitionCondition::Distance;
    Layer.MotionBlocks[1].TransitionDistanceCm=100.f;
    TestFalse(TEXT("Distance-driven entry cannot synchronize group membership"),
        FBarrageStackPrograms::CompileMotion(Layer, Program));
    return true;
}
#endif
