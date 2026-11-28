#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageSimulation.h"
#include "BarragePatternPreviewModel.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage61
{
    constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage61StationaryFacingLaunch,
    "Barrage.Compatibility.Stationary.TrackerFacingBecomesLaunchHeading", Barrage61::Flags)
bool FBarrage61StationaryFacingLaunch::RunTest(const FString&)
{
    FBarrageSpawnParams S;
    S.Velocity = FVector(100,0,0);
    S.Lifetime = 5.f;
    S.GravityMode = EBarrageGravityMode::None;
    S.ReleaseGravityMode = EBarrageGravityMode::None;
    S.bHasTrackerTarget = true;
    S.TrackerTargetPosition = FVector(0,1000,0);
    S.MotionProgram.NumPhases = 2;
    S.MotionProgram.Phases[0].bStationary = true;
    S.MotionProgram.Phases[0].bTracker = true;
    S.MotionProgram.Phases[0].TrackerTurnRateDegrees = 180.f;
    S.MotionProgram.Phases[0].TransitionCondition = EBarrageMotionTransitionCondition::Age;
    S.MotionProgram.Phases[0].EndAgeSeconds = 1.f;
    S.MotionProgram.Phases[1].Mode = EBarrageMotionMode::FreeFlight;
    FBarrageSimulation Sim;
    const FBarrageProjectileHandle H = Sim.Spawn(S);
    if (!TestTrue(TEXT("Stationary Tracker launch accepted"), H.IsSet())) return false;
    Sim.Step(0.5f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Hold;
    if (!TestTrue(TEXT("Stationary snapshot"), Sim.GetSnapshot(H, Hold))) return false;
    TestTrue(TEXT("Stationary projectile does not move"), Hold.Position.IsNearlyZero());
    TestTrue(TEXT("Stationary has no translation velocity"), Hold.Velocity.IsNearlyZero());
    TestTrue(TEXT("Facing has rotated toward the target"), Hold.FacingDirection.Y > .99);
    Sim.Step(0.6f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Launch;
    if (!TestTrue(TEXT("Launch snapshot"), Sim.GetSnapshot(H, Launch))) return false;
    TestTrue(TEXT("Launch follows tracked heading rather than initial X direction"),
        Launch.Position.Y > 9.0 && FMath::Abs(Launch.Position.X) < .5);
    TestTrue(TEXT("Launch preserves profile speed"), FMath::IsNearlyEqual(Launch.Velocity.Size(), 100.0, .1));
    TestTrue(TEXT("Velocity follows tracked heading"), Launch.Velocity.GetSafeNormal().Y > .99);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage61StationaryPreviewLaunch,
    "Barrage.Editor.Preview.StationaryTrackerLaunchHeading", Barrage61::Flags)
bool FBarrage61StationaryPreviewLaunch::RunTest(const FString&)
{
    UBarragePattern* Pattern = NewObject<UBarragePattern>(GetTransientPackage());
    Pattern->Projectile = NewObject<UBarrageProjectileProfile>(Pattern);
    Pattern->Projectile->Speed = 100.f;
    Pattern->Projectile->Lifetime = 5.f;
    Pattern->Projectile->GravityMode = EBarrageGravityMode::None;
    Pattern->InitializeNewPattern();
    FBarragePatternLayer& L = Pattern->Layers[0];
    L.Settings.Formation = EBarrageFormation::Point;
    L.Settings.Count = 1;
    L.FormationBlocks[0].Geometry = L.Settings;
    FBarrageMotionBlock Stationary;
    Stationary.BlockId = FGuid::NewGuid();
    Stationary.Movement = EBarrageMovementMode::Stationary;
    FBarrageMotionBlock Tracker;
    Tracker.BlockId = FGuid::NewGuid();
    Tracker.Kind = EBarrageMotionBlockKind::Tracker;
    Tracker.TrackerTurnRateDegrees = 180.f;
    FBarrageMotionBlock Gate;
    Gate.BlockId = FGuid::NewGuid();
    Gate.Kind = EBarrageMotionBlockKind::Transition;
    Gate.TransitionAgeSeconds = 1.f;
    FBarrageMotionBlock Profile;
    Profile.BlockId = FGuid::NewGuid();
    Profile.Movement = EBarrageMovementMode::Profile;
    L.MotionBlocks = {Stationary, Tracker, Gate, Profile};
    FBarragePatternPreviewModel Preview;
    FBarragePreviewTarget Target;
    Target.bEnabled = true;
    Target.bPingPong = false;
    Target.Center = FVector(0,1000,0);
    Target.HalfRangeCm = 0.f;
    Target.SpeedCmPerSecond = 0.f;
    Preview.SetTarget(Target);
    if (!TestTrue(TEXT("Stationary aiming preview compiles"), Preview.Rebuild(Pattern)) ||
        !TestTrue(TEXT("One preview projectile"), Preview.GetCount() == 1)) return false;
    const FVector AtHold = Preview.EvaluatePosition(0, .5);
    const FVector AtLaunch = Preview.EvaluatePosition(0, 1.1);
    TestTrue(TEXT("Stationary preview stays fixed"), AtHold.IsNearlyZero(.01));
    TestTrue(TEXT("Preview launches in tracked direction"), AtLaunch.Y > 9.0 && FMath::Abs(AtLaunch.X) < .5);
    return true;
}
#endif
