#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"
#include "BarragePatternPreviewModel.h"
#include "BarrageSimulation.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage68
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
FBarrageMotionBlock Movement(EBarrageMovementMode Mode)
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid();
    B.Kind = EBarrageMotionBlockKind::Movement;
    B.Movement = Mode; B.TurnRateDegrees = 90.f;
    if (Mode == EBarrageMovementMode::GroupOrbit) B.GroupTravelVelocity = FVector(100, 0, 0);
    return B;
}
FBarrageMotionBlock Boundary(EBarrageMotionTransitionCondition Condition, float TimeOrDistance,
    EBarrageTransitionSpeedPolicy Policy = EBarrageTransitionSpeedPolicy::PreserveVelocity, float Speed = 100.f)
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid(); B.Kind = EBarrageMotionBlockKind::Transition;
    B.TransitionCondition = Condition; B.TransitionAgeSeconds = TimeOrDistance;
    B.TransitionDistanceCm = TimeOrDistance; B.ExitSpeedPolicy = Policy;
    B.ExitCustomSpeedCmPerSecond = Speed;
    return B;
}
FBarrageMotionBlock Tracker(float Turn)
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid(); B.Kind = EBarrageMotionBlockKind::Tracker;
    B.TrackerTurnRateDegrees = Turn;
    return B;
}
UBarragePattern* NewPattern(int32 Count = 1, bool bRing = false)
{
    UBarragePattern* P = NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile = NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed = 100.f;
    P->Projectile->Lifetime = 7.f;
    P->Projectile->GravityMode = EBarrageGravityMode::None;
    P->InitializeNewPattern();
    P->Layers[0].Settings.Count = Count;
    P->Layers[0].Settings.Formation = bRing ? EBarrageFormation::Ring : EBarrageFormation::Point;
    P->Layers[0].Settings.Radius = bRing ? 100.f : 0.f;
    P->Layers[0].FormationBlocks[0].Geometry = P->Layers[0].Settings;
    return P;
}
float ObservedSpeed(FBarragePatternPreviewModel& Preview, int32 Index, double Time)
{
    const double Delta = .001;
    return float((Preview.EvaluatePosition(Index, Time + Delta) - Preview.EvaluatePosition(Index, Time)).Size() / Delta);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68RapidCascade,
    "Barrage.Compatibility.Stress.RapidAgeCascadeAndCustomHandoffs", Barrage68::Flags)
bool FBarrage68RapidCascade::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern();
    P->Layers[0].MotionBlocks = {
        Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, .02f, EBarrageTransitionSpeedPolicy::CustomSpeed, 125.f),
        Movement(EBarrageMovementMode::Curved),
        Boundary(EBarrageMotionTransitionCondition::Age, .04f, EBarrageTransitionSpeedPolicy::CustomSpeed, 200.f),
        Movement(EBarrageMovementMode::Curved),
        Boundary(EBarrageMotionTransitionCondition::Age, .06f, EBarrageTransitionSpeedPolicy::CustomSpeed, 75.f),
        Movement(EBarrageMovementMode::Profile) };
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Rapid cascade preview builds"), Preview.Rebuild(P))) return false;
    const auto Events = Preview.EvaluateMotionEvents(0, .2);
    if (!TestEqual(TEXT("Three transitions in 60 ms"), Events.Num(), 3)) return false;
    const double Times[] = {.02, .04, .06};
    const float Speeds[] = {125.f, 200.f, 75.f};
    for (int32 I = 0; I < 3; ++I)
    {
        TestTrue(*FString::Printf(TEXT("Cascade event %d timestamp"), I), FMath::IsNearlyEqual(Events[I].Time, Times[I], .002));
        TestEqual(*FString::Printf(TEXT("Cascade event %d incoming phase"), I), Events[I].ToPhase, I+1);
        TestTrue(*FString::Printf(TEXT("Cascade event %d speed"), I), FMath::IsNearlyEqual(ObservedSpeed(Preview, 0, Events[I].Time), Speeds[I], 1.5f));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68Horizon,
    "Barrage.Compatibility.Stress.EventHorizonDoesNotFabricateFutureBoundaries", Barrage68::Flags)
bool FBarrage68Horizon::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern();
    P->Layers[0].MotionBlocks = {Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, .5f), Movement(EBarrageMovementMode::Curved),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.f), Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.5f), Movement(EBarrageMovementMode::Curved)};
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Horizon preview builds"), Preview.Rebuild(P))) return false;
    const double Horizons[] = {.25, .75, 1.25, 2.};
    const int32 Expected[] = {0, 1, 2, 3};
    for (int32 I = 0; I < 4; ++I)
        TestEqual(*FString::Printf(TEXT("Event horizon %d"), I), Preview.EvaluateMotionEvents(0, Horizons[I]).Num(), Expected[I]);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68PreviewRepeatability,
    "Barrage.Compatibility.Stress.PreviewRandomAccessRepeatability", Barrage68::Flags)
bool FBarrage68PreviewRepeatability::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern();
    P->Layers[0].MotionBlocks = {Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, .5f, EBarrageTransitionSpeedPolicy::CustomSpeed, 175.f),
        Movement(EBarrageMovementMode::Curved),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.5f, EBarrageTransitionSpeedPolicy::ProfileSpeed),
        Movement(EBarrageMovementMode::Profile)};
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Repeatability preview builds"), Preview.Rebuild(P))) return false;
    const double Times[] = {0., .125, .5, .501, 1.3, 1.5, 1.501, 2.5};
    FVector Baseline[UE_ARRAY_COUNT(Times)];
    for (int32 I = 0; I < UE_ARRAY_COUNT(Times); ++I) Baseline[I] = Preview.EvaluatePosition(0, Times[I]);
    // Scrub backward then forward repeatedly, as the actual editor does.
    for (int32 Pass = 0; Pass < 8; ++Pass)
    {
        for (int32 I = UE_ARRAY_COUNT(Times)-1; I >= 0; --I)
            TestTrue(TEXT("Backward/forward scrub returns identical position"),
                Preview.EvaluatePosition(0, Times[I]).Equals(Baseline[I], .0001));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68NextEmissionStagger,
    "Barrage.Compatibility.Stress.SixEmissionsNoPhantomFinalRelease", Barrage68::Flags)
bool FBarrage68NextEmissionStagger::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern();
    P->Layers[0].MotionBlocks = {Movement(EBarrageMovementMode::Stationary),
        Boundary(EBarrageMotionTransitionCondition::NextEmission, 0.f, EBarrageTransitionSpeedPolicy::CustomSpeed, 180.f),
        Movement(EBarrageMovementMode::Curved)};
    FBarrageEmissionBlock Repeat;
    Repeat.BlockId = FGuid::NewGuid(); Repeat.Kind = EBarrageEmissionBlockKind::Repeat;
    Repeat.RepeatCount = 6; Repeat.IntervalSeconds = .1f;
    P->Layers[0].EmissionBlocks.Add(Repeat);
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Staggered preview builds"), Preview.Rebuild(P))) return false;
    if (!TestEqual(TEXT("Six emitted projectiles"), Preview.GetCount(), 6)) return false;
    for (int32 I = 0; I < 6; ++I)
    {
        const auto Events = Preview.EvaluateMotionEvents(I, 1.5);
        if (I == 5) { TestEqual(TEXT("Last projectile has no next emission"), Events.Num(), 0); continue; }
        if (!TestEqual(TEXT("Each earlier projectile transitions once"), Events.Num(), 1)) continue;
        TestTrue(TEXT("Exact stagger boundary"), FMath::IsNearlyEqual(Events[0].Time, (I+1)*.1, .002));
        TestTrue(TEXT("Speed normalized on stagger release"), FMath::IsNearlyEqual(ObservedSpeed(Preview, I, Events[0].Time), 180.f, 1.5f));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68GroupReturn,
    "Barrage.Compatibility.Stress.GroupOrbitReturnTwoPolicyOwnership", Barrage68::Flags)
bool FBarrage68GroupReturn::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern(8, true);
    P->Layers[0].MotionBlocks = {Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, .4f), Movement(EBarrageMovementMode::GroupOrbit),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.2f, EBarrageTransitionSpeedPolicy::CustomSpeed, 220.f),
        Movement(EBarrageMovementMode::Curved), Boundary(EBarrageMotionTransitionCondition::Age, 1.8f),
        Movement(EBarrageMovementMode::GroupOrbit),
        Boundary(EBarrageMotionTransitionCondition::Age, 2.6f, EBarrageTransitionSpeedPolicy::ProfileSpeed),
        Movement(EBarrageMovementMode::Profile)};
    FBarrageMotionProgram Program;
    if (!TestTrue(TEXT("Group return compiles"), FBarrageStackPrograms::CompileMotion(P->Layers[0], Program))) return false;
    TestEqual(TEXT("Five phases compile"), int32(Program.NumPhases), 5);
    TestEqual(TEXT("First group exit custom policy"), int32(Program.Phases[1].ExitSpeedPolicy), int32(EBarrageTransitionSpeedPolicy::CustomSpeed));
    TestEqual(TEXT("Second group exit profile policy"), int32(Program.Phases[3].ExitSpeedPolicy), int32(EBarrageTransitionSpeedPolicy::ProfileSpeed));
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Group return preview builds"), Preview.Rebuild(P))) return false;
    for (int32 Shot=0; Shot < Preview.GetCount(); ++Shot)
    {
        const auto Events = Preview.EvaluateMotionEvents(Shot, 3.);
        if (!TestEqual(TEXT("Four group lifecycle transitions"), Events.Num(), 4)) continue;
        const double Ages[] = {.4, 1.2, 1.8, 2.6};
        for (int32 I=0; I<4; ++I)
            TestTrue(TEXT("Group reentry transition age"), FMath::IsNearlyEqual(Events[I].Time, Ages[I], .002));
        TestTrue(TEXT("First group exit magnitude"), FMath::IsNearlyEqual(ObservedSpeed(Preview, Shot, 1.2), 220.f, 2.f));
        TestTrue(TEXT("Second group exit magnitude"), FMath::IsNearlyEqual(ObservedSpeed(Preview, Shot, 2.6), 100.f, 2.f));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68DistanceAge,
    "Barrage.Compatibility.Stress.DistanceThenAgeAbsoluteBoundary", Barrage68::Flags)
bool FBarrage68DistanceAge::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern();
    P->Layers[0].MotionBlocks = {Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Distance, 50.f, EBarrageTransitionSpeedPolicy::CustomSpeed, 250.f),
        Movement(EBarrageMovementMode::Curved),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.25f, EBarrageTransitionSpeedPolicy::ProfileSpeed),
        Movement(EBarrageMovementMode::Profile)};
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Mixed condition preview builds"), Preview.Rebuild(P))) return false;
    const auto Events = Preview.EvaluateMotionEvents(0, 2.);
    if (!TestEqual(TEXT("Two mixed-condition events"), Events.Num(), 2)) return false;
    TestEqual(TEXT("First event is distance"), int32(Events[0].Condition), int32(EBarrageMotionTransitionCondition::Distance));
    TestEqual(TEXT("Second event is age"), int32(Events[1].Condition), int32(EBarrageMotionTransitionCondition::Age));
    TestTrue(TEXT("Distance reached at half second"), FMath::IsNearlyEqual(Events[0].Time, .5, .002));
    TestTrue(TEXT("Age remains absolute at 1.25s"), FMath::IsNearlyEqual(Events[1].Time, 1.25, .002));
    TestTrue(TEXT("Custom speed at first event"), FMath::IsNearlyEqual(ObservedSpeed(Preview, 0, Events[0].Time), 250.f, 2.f));
    TestTrue(TEXT("Profile speed at second event"), FMath::IsNearlyEqual(ObservedSpeed(Preview, 0, Events[1].Time), 100.f, 2.f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68TrackerPhase,
    "Barrage.Compatibility.Stress.TrackerOwnershipAcrossPhaseChange", Barrage68::Flags)
bool FBarrage68TrackerPhase::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern(8, true);
    P->Layers[0].MotionBlocks = {Movement(EBarrageMovementMode::GroupOrbit), Tracker(45.f),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.f, EBarrageTransitionSpeedPolicy::CustomSpeed, 210.f),
        Movement(EBarrageMovementMode::Curved), Tracker(180.f),
        Boundary(EBarrageMotionTransitionCondition::Age, 2.f, EBarrageTransitionSpeedPolicy::ProfileSpeed),
        Movement(EBarrageMovementMode::Profile)};
    FBarrageMotionProgram Program;
    if (!TestTrue(TEXT("Multi-tracker compiles"), FBarrageStackPrograms::CompileMotion(P->Layers[0], Program))) return false;
    TestEqual(TEXT("Three phases"), int32(Program.NumPhases), 3);
    TestTrue(TEXT("First phase owns tracker"), Program.Phases[0].bTracker);
    TestTrue(TEXT("Second phase owns tracker"), Program.Phases[1].bTracker);
    TestFalse(TEXT("Final phase has no inherited tracker"), Program.Phases[2].bTracker);
    TestTrue(TEXT("First tracker turn rate preserved"), FMath::IsNearlyEqual(Program.Phases[0].TrackerTurnRateDegrees, 45.f));
    TestTrue(TEXT("Second tracker turn rate preserved"), FMath::IsNearlyEqual(Program.Phases[1].TrackerTurnRateDegrees, 180.f));
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Multi-tracker preview builds"), Preview.Rebuild(P))) return false;
    for (int32 I=0; I<Preview.GetCount(); ++I)
    {
        const auto Events = Preview.EvaluateMotionEvents(I, 2.5);
        if (!TestEqual(TEXT("Two tracker phase boundaries"), Events.Num(), 2)) continue;
        TestTrue(TEXT("First tracker phase exit time"), FMath::IsNearlyEqual(Events[0].Time, 1., .002));
        TestTrue(TEXT("Second tracker phase exit time"), FMath::IsNearlyEqual(Events[1].Time, 2., .002));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68RuntimeStep,
    "Barrage.Compatibility.Stress.RuntimeAgeCascadeStepPartition", Barrage68::Flags)
bool FBarrage68RuntimeStep::RunTest(const FString&)
{
    FBarrageSpawnParams S;
    S.Position = FVector::ZeroVector;
    S.Velocity = FVector(100,0,0);
    S.TransitionLaunchVelocity = S.Velocity;
    S.Lifetime = 5.f;
    S.GravityMode = EBarrageGravityMode::None;
    S.ReleaseGravityMode = EBarrageGravityMode::None;
    S.MotionProgram.NumPhases = 4;
    const float Times[] = {.02f,.04f,.06f};
    const float Speeds[] = {125.f,200.f,75.f};
    for (int32 I=0; I<4; ++I)
    {
        S.MotionProgram.Phases[I].Mode = EBarrageMotionMode::FreeFlight;
        if (I<3)
        {
            S.MotionProgram.Phases[I].EndAgeSeconds = Times[I];
            S.MotionProgram.Phases[I].ExitSpeedPolicy = EBarrageTransitionSpeedPolicy::CustomSpeed;
            S.MotionProgram.Phases[I].ExitCustomSpeedCmPerSecond = Speeds[I];
        }
    }
    auto Run = [&S](int32 Steps)
    {
        FBarrageSimulation Sim;
        const FBarrageProjectileHandle H = Sim.Spawn(S);
        for (int32 I=0; I<Steps; ++I)
            Sim.Step(.1f / Steps, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
        FBarrageProjectileSnapshot Snap;
        return Sim.GetSnapshot(H, Snap) ? Snap : FBarrageProjectileSnapshot();
    };
    const FBarrageProjectileSnapshot Whole = Run(1);
    const FBarrageProjectileSnapshot Split = Run(10);
    TestTrue(TEXT("Single step final velocity 75 cm/s"), FMath::IsNearlyEqual(Whole.Velocity.Size(),75.f,.5f));
    TestTrue(TEXT("Partitioned final velocity 75 cm/s"), FMath::IsNearlyEqual(Split.Velocity.Size(),75.f,.5f));
    TestTrue(TEXT("Velocity invariant to step partition"), Whole.Velocity.Equals(Split.Velocity,.5f));
    TestTrue(TEXT("Position invariant to step partition"), Whole.Position.Equals(Split.Position,.5f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68FivePolicyRelay,
    "Barrage.Compatibility.Stress.FivePhaseMixedExitPolicies", Barrage68::Flags)
bool FBarrage68FivePolicyRelay::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern();
    P->Layers[0].MotionBlocks = {
        Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, .5f, EBarrageTransitionSpeedPolicy::CustomSpeed, 180.f),
        Movement(EBarrageMovementMode::Curved),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.f, EBarrageTransitionSpeedPolicy::ProfileSpeed),
        Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, 1.5f),
        Movement(EBarrageMovementMode::Stationary),
        Boundary(EBarrageMotionTransitionCondition::Age, 2.f, EBarrageTransitionSpeedPolicy::CustomSpeed, 260.f),
        Movement(EBarrageMovementMode::Profile)};
    FBarrageMotionProgram Program;
    if (!TestTrue(TEXT("Five-phase relay compiles"), FBarrageStackPrograms::CompileMotion(P->Layers[0], Program))) return false;
    TestEqual(TEXT("Five independent phases"), int32(Program.NumPhases), 5);
    const EBarrageTransitionSpeedPolicy Policies[] = {
        EBarrageTransitionSpeedPolicy::CustomSpeed, EBarrageTransitionSpeedPolicy::ProfileSpeed,
        EBarrageTransitionSpeedPolicy::PreserveVelocity, EBarrageTransitionSpeedPolicy::CustomSpeed};
    for (int32 I=0; I<4; ++I)
        TestEqual(TEXT("Per-boundary policy survives compile"), int32(Program.Phases[I].ExitSpeedPolicy), int32(Policies[I]));
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Five-phase relay preview builds"), Preview.Rebuild(P))) return false;
    const auto Events = Preview.EvaluateMotionEvents(0, 2.5);
    if (!TestEqual(TEXT("Four events"), Events.Num(), 4)) return false;
    const double Ages[] = {.5,1.,1.5,2.};
    for (int32 I=0; I<4; ++I)
    {
        TestEqual(TEXT("No skipped phase"), Events[I].ToPhase, I+1);
        TestTrue(TEXT("Exact relay boundary"), FMath::IsNearlyEqual(Events[I].Time, Ages[I], .002));
    }
    TestTrue(TEXT("First custom speed 180 cm/s"), FMath::IsNearlyEqual(ObservedSpeed(Preview, 0, .5), 180.f, 1.5f));
    TestTrue(TEXT("Profile speed resets to 100 cm/s"), FMath::IsNearlyEqual(ObservedSpeed(Preview, 0, 1.), 100.f, 1.5f));
    TestTrue(TEXT("Stationary phase has no position travel"), Preview.EvaluatePosition(0,1.75).Equals(Preview.EvaluatePosition(0,1.6),.05));
    TestTrue(TEXT("Stationary custom launch 260 cm/s"), FMath::IsNearlyEqual(ObservedSpeed(Preview, 0, 2.), 260.f, 1.5f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68BoundaryCoarseSampling,
    "Barrage.Compatibility.Stress.BoundaryEventsIndependentOfTimelineSampleRate", Barrage68::Flags)
bool FBarrage68BoundaryCoarseSampling::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern();
    P->Layers[0].MotionBlocks = {
        Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age, .123f, EBarrageTransitionSpeedPolicy::CustomSpeed, 150.f),
        Movement(EBarrageMovementMode::Curved),
        Boundary(EBarrageMotionTransitionCondition::Age, .456f, EBarrageTransitionSpeedPolicy::ProfileSpeed),
        Movement(EBarrageMovementMode::Profile)};
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Off-grid timeline preview builds"), Preview.Rebuild(P))) return false;
    // Mimic a coarse 10 Hz preview and a fine 120 Hz preview. The event evaluator must
    // not depend on either sample cadence or which times have already been visited.
    for (int32 I=0; I<=10; ++I) { const FVector Position = Preview.EvaluatePosition(0,I*.1); TestFalse(TEXT("10 Hz sample is finite"), Position.ContainsNaN()); }
    const auto Coarse = Preview.EvaluateMotionEvents(0, 1.);
    for (int32 I=120; I>=0; --I) { const FVector Position = Preview.EvaluatePosition(0,I/120.); TestFalse(TEXT("120 Hz sample is finite"), Position.ContainsNaN()); }
    const auto Fine = Preview.EvaluateMotionEvents(0, 1.);
    if (!TestEqual(TEXT("Both queries produce two events"), Coarse.Num(), 2) ||
        !TestEqual(TEXT("Fine queries produce two events"), Fine.Num(), 2)) return false;
    const double Authored[] = {.123,.456};
    for (int32 I=0; I<2; ++I)
    {
        TestTrue(TEXT("Coarse report boundary is exact"), FMath::IsNearlyEqual(Coarse[I].Time, Authored[I], .002));
        TestTrue(TEXT("Fine report boundary is exact"), FMath::IsNearlyEqual(Fine[I].Time, Authored[I], .002));
        TestTrue(TEXT("Boundary unchanged by sampling"), FMath::IsNearlyEqual(Coarse[I].Time, Fine[I].Time, .00001));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68GroupRepeatedScrub,
    "Barrage.Compatibility.Stress.GroupOrbitRandomAccessAfterReentry", Barrage68::Flags)
bool FBarrage68GroupRepeatedScrub::RunTest(const FString&)
{
    using namespace Barrage68;
    UBarragePattern* P = NewPattern(8,true);
    P->Layers[0].MotionBlocks = { Movement(EBarrageMovementMode::Profile),
        Boundary(EBarrageMotionTransitionCondition::Age,.4f), Movement(EBarrageMovementMode::GroupOrbit),
        Boundary(EBarrageMotionTransitionCondition::Age,1.2f, EBarrageTransitionSpeedPolicy::CustomSpeed,220.f),
        Movement(EBarrageMovementMode::Curved), Boundary(EBarrageMotionTransitionCondition::Age,1.8f),
        Movement(EBarrageMovementMode::GroupOrbit),
        Boundary(EBarrageMotionTransitionCondition::Age,2.6f,EBarrageTransitionSpeedPolicy::ProfileSpeed),
        Movement(EBarrageMovementMode::Profile) };
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Group scrub preview builds"), Preview.Rebuild(P))) return false;
    const double Times[] = {.1,.4,.8,1.2,1.5,1.8,2.3,2.6,3.};
    for (int32 Shot=0; Shot<Preview.GetCount(); ++Shot)
    {
        FVector Baseline[UE_ARRAY_COUNT(Times)];
        for (int32 I=0; I<UE_ARRAY_COUNT(Times); ++I) Baseline[I] = Preview.EvaluatePosition(Shot,Times[I]);
        for (int32 Pass=0; Pass<3; ++Pass)
            for (int32 I=UE_ARRAY_COUNT(Times)-1; I>=0; --I)
                TestTrue(TEXT("Group reentry deterministic on reverse scrub"),
                    Preview.EvaluatePosition(Shot,Times[I]).Equals(Baseline[I],.001));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage68RuntimePolicyIsolation,
    "Barrage.Compatibility.Stress.RuntimeThreeBoundaryPolicySequence", Barrage68::Flags)
bool FBarrage68RuntimePolicyIsolation::RunTest(const FString&)
{
    FBarrageSpawnParams S;
    S.Velocity = FVector(100,0,0);
    S.TransitionLaunchVelocity = S.Velocity;
    S.Lifetime=5.f;
    S.GravityMode=EBarrageGravityMode::None;
    S.ReleaseGravityMode=EBarrageGravityMode::None;
    S.MotionProgram.NumPhases=4;
    const float Ages[] = {.5f,1.f,1.5f};
    for (int32 I=0; I<4; ++I)
    {
        S.MotionProgram.Phases[I].Mode=EBarrageMotionMode::FreeFlight;
        if (I<3) S.MotionProgram.Phases[I].EndAgeSeconds=Ages[I];
    }
    S.MotionProgram.Phases[0].ExitSpeedPolicy=EBarrageTransitionSpeedPolicy::CustomSpeed;
    S.MotionProgram.Phases[0].ExitCustomSpeedCmPerSecond=175.f;
    S.MotionProgram.Phases[1].ExitSpeedPolicy=EBarrageTransitionSpeedPolicy::ProfileSpeed;
    S.MotionProgram.Phases[2].ExitSpeedPolicy=EBarrageTransitionSpeedPolicy::PreserveVelocity;
    auto Run = [&S](float Step)
    {
        FBarrageSimulation Sim;
        const FBarrageProjectileHandle H=Sim.Spawn(S);
        const int32 N=FMath::RoundToInt(2.f/Step);
        for (int32 I=0; I<N; ++I) Sim.Step(Step,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
        FBarrageProjectileSnapshot Snap;
        return Sim.GetSnapshot(H,Snap) ? Snap : FBarrageProjectileSnapshot();
    };
    const auto Coarse=Run(.5f);
    const auto Fine=Run(.01f);
    TestTrue(TEXT("Profile exit restores 100 cm/s"), FMath::IsNearlyEqual(Coarse.Velocity.Size(),100.f,.5f));
    TestTrue(TEXT("Preserve exit retains profile 100 cm/s"), FMath::IsNearlyEqual(Fine.Velocity.Size(),100.f,.5f));
    TestTrue(TEXT("Long relay velocity step invariant"), Coarse.Velocity.Equals(Fine.Velocity,.5f));
    TestTrue(TEXT("Long relay position step invariant"), Coarse.Position.Equals(Fine.Position,.5f));
    return true;
}
#endif
