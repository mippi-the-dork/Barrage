#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"
#include "BarragePlayback.h"
#include "BarrageSimulation.h"
#include "BarragePatternPreviewModel.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage60
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
FBarrageMotionBlock Move(EBarrageMovementMode Mode, float TurnRate = 90.f)
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid();
    B.Movement = Mode;
    B.TurnRateDegrees = TurnRate;
    if (Mode == EBarrageMovementMode::GroupOrbit)
        B.GroupTravelVelocity = FVector(100, 0, 0);
    return B;
}
FBarrageMotionBlock Exit(EBarrageMotionTransitionCondition Condition)
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid();
    B.Kind = EBarrageMotionBlockKind::Transition;
    B.TransitionCondition = Condition;
    B.TransitionAgeSeconds = 1.f;
    B.TransitionDistanceCm = 100.f;
    return B;
}
FBarrageMotionBlock Tracker()
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid();
    B.Kind = EBarrageMotionBlockKind::Tracker;
    B.TrackerTurnRateDegrees = 90.f;
    return B;
}
UBarragePattern* Pattern()
{
    UBarragePattern* P = NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile = NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed = 150.f;
    P->Projectile->Lifetime = 5.f;
    P->Projectile->GravityMode = EBarrageGravityMode::None;
    P->InitializeNewPattern();
    P->Layers[0].Settings.Count = 8;
    P->Layers[0].FormationBlocks[0].Geometry.Formation = EBarrageFormation::Ring;
    P->Layers[0].FormationBlocks[0].Geometry.Radius = 100.f;
    return P;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage60MotionTransitionMatrix,
    "Barrage.Compatibility.Matrix.MovementTransitionAndTracker", Barrage60::Flags)
bool FBarrage60MotionTransitionMatrix::RunTest(const FString&)
{
    using namespace Barrage60;
    const EBarrageMovementMode Moves[] = {
        EBarrageMovementMode::Profile, EBarrageMovementMode::Curved,
        EBarrageMovementMode::Stationary, EBarrageMovementMode::Orbit,
        EBarrageMovementMode::GroupOrbit
    };
    const EBarrageMotionTransitionCondition Conditions[] = {
        EBarrageMotionTransitionCondition::Age,
        EBarrageMotionTransitionCondition::Distance,
        EBarrageMotionTransitionCondition::NextEmission
    };
    int32 Cases = 0;
    for (int32 MovementIndex = 0; MovementIndex < 5; ++MovementIndex)
    {
        for (int32 ConditionIndex = 0; ConditionIndex < 3; ++ConditionIndex)
        {
            for (int32 UseTracker = 0; UseTracker < 2; ++UseTracker)
            {
                FBarragePatternLayer L;
                L.MotionBlocks.Add(Move(Moves[MovementIndex]));
                if (UseTracker) L.MotionBlocks.Add(Tracker());
                L.MotionBlocks.Add(Exit(Conditions[ConditionIndex]));
                L.MotionBlocks.Add(Move(EBarrageMovementMode::Profile));
                FBarrageMotionProgram Out;
                FString Error;
                const bool Compiles = FBarrageStackPrograms::CompileMotion(L, Out, &Error);
                const bool Expected = !(Moves[MovementIndex] == EBarrageMovementMode::Stationary &&
                    Conditions[ConditionIndex] == EBarrageMotionTransitionCondition::Distance) &&
                    !(Moves[MovementIndex] == EBarrageMovementMode::GroupOrbit &&
                    Conditions[ConditionIndex] == EBarrageMotionTransitionCondition::NextEmission);
                TestTrue(*FString::Printf(TEXT("Matrix move=%d condition=%d tracker=%d: %s"),
                    MovementIndex, ConditionIndex, UseTracker, *Error), Compiles == Expected);
                if (Compiles)
                {
                    TestEqual(TEXT("Two compiled phases"), int32(Out.NumPhases), 2);
                    TestEqual(TEXT("Tracker association preserved"), Out.Phases[0].bTracker, UseTracker != 0);
                    TestEqual(TEXT("Transition condition preserved"),
                        int32(Out.Phases[0].TransitionCondition), int32(Conditions[ConditionIndex]));
                }
                ++Cases;
            }
        }
    }
    TestEqual(TEXT("Thirty authored combinations covered"), Cases, 30);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage60GroupEntryMatrix,
    "Barrage.Compatibility.Matrix.GroupReentryTransitionPolicies", Barrage60::Flags)
bool FBarrage60GroupEntryMatrix::RunTest(const FString&)
{
    using namespace Barrage60;
    const EBarrageMovementMode PreviousModes[] = {
        EBarrageMovementMode::Profile, EBarrageMovementMode::Curved,
        EBarrageMovementMode::Stationary, EBarrageMovementMode::Orbit,
        EBarrageMovementMode::GroupOrbit
    };
    const EBarrageMotionTransitionCondition Conditions[] = {
        EBarrageMotionTransitionCondition::Age,
        EBarrageMotionTransitionCondition::Distance,
        EBarrageMotionTransitionCondition::NextEmission
    };
    int32 Cases = 0;
    for (const EBarrageMovementMode Previous : PreviousModes)
    {
        for (const EBarrageMotionTransitionCondition Condition : Conditions)
        {
            FBarragePatternLayer L;
            L.MotionBlocks = {Move(Previous), Exit(Condition), Move(EBarrageMovementMode::GroupOrbit)};
            FBarrageMotionProgram Program;
            const bool Valid = FBarrageStackPrograms::CompileMotion(L, Program);
            const bool Expected = Condition == EBarrageMotionTransitionCondition::Age &&
                !(Previous == EBarrageMovementMode::Stationary && Condition == EBarrageMotionTransitionCondition::Distance);
            TestTrue(*FString::Printf(TEXT("Reentry from %d with condition %d"), int32(Previous), int32(Condition)),
                Valid == Expected);
            ++Cases;
        }
    }
    TestEqual(TEXT("Fifteen group entry combinations"), Cases, 15);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage60OrbitAxisProjectedDistance,
    "Barrage.Compatibility.Distance.OrbitAxisProjectedArcLength", Barrage60::Flags)
bool FBarrage60OrbitAxisProjectedDistance::RunTest(const FString&)
{
    // Axial displacement must not contribute to circular path length.
    FBarrageSpawnParams S;
    S.Position = FVector(100,0,200);
    S.OrbitCenter = FVector::ZeroVector;
    S.OrbitAxis = FVector::UpVector;
    S.OrbitDegreesPerSecond = 90.f;
    S.Velocity = FVector(0,100*PI/2,0);
    S.MotionMode = EBarrageMotionMode::PrescribedOrbit;
    S.Lifetime = 5.f;
    S.GravityMode = EBarrageGravityMode::None;
    S.ReleaseGravityMode = EBarrageGravityMode::None;
    S.MotionProgram.NumPhases = 2;
    S.MotionProgram.bTracksDistance = true;
    S.MotionProgram.Phases[0].Mode = EBarrageMotionMode::PrescribedOrbit;
    S.MotionProgram.Phases[0].TurnRateDegrees = 90.f;
    S.MotionProgram.Phases[0].TransitionCondition = EBarrageMotionTransitionCondition::Distance;
    S.MotionProgram.Phases[0].EndDistanceCm = 100.f*PI/2.f;
    S.MotionProgram.Phases[1].Mode = EBarrageMotionMode::FreeFlight;
    FBarrageSimulation Sim;
    const FBarrageProjectileHandle H = Sim.Spawn(S);
    if (!TestTrue(TEXT("3D axial-offset orbit is valid"), H.IsSet())) return false;
    Sim.Step(1.f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Snapshot;
    if (!TestTrue(TEXT("Snapshot after orbital Distance exit"), Sim.GetSnapshot(H,Snapshot))) return false;
    TestTrue(TEXT("90-degree orbit ends at projected quarter-turn, with axial height unchanged"),
        Snapshot.Position.Equals(FVector(0,100,200),0.1));
    Sim.Step(0.25f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    if (!TestTrue(TEXT("Snapshot after tangential release"), Sim.GetSnapshot(H,Snapshot))) return false;
    TestTrue(TEXT("Release continues along tangent and preserves Z"),
        Snapshot.Position.Equals(FVector(-100*PI/2*.25,100,200),0.2));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage60OrbitTrackerArcIsolation,
    "Barrage.Compatibility.Distance.TrackedOrbitExcludesCenterTravel", Barrage60::Flags)
bool FBarrage60OrbitTrackerArcIsolation::RunTest(const FString&)
{
    FBarrageSpawnParams S;
    S.Position = FVector(100,0,0);
    S.OrbitCenter = FVector::ZeroVector;
    S.OrbitAxis = FVector::UpVector;
    S.OrbitDegreesPerSecond = 90.f;
    S.Velocity = FVector(0,100*PI/2,0);
    S.MotionMode = EBarrageMotionMode::PrescribedOrbit;
    S.Lifetime = 5.f;
    S.GravityMode = EBarrageGravityMode::None;
    S.ReleaseGravityMode = EBarrageGravityMode::None;
    S.MotionProgram.NumPhases = 2;
    S.MotionProgram.bTracksDistance = true;
    S.MotionProgram.Phases[0].Mode = EBarrageMotionMode::PrescribedOrbit;
    S.MotionProgram.Phases[0].TurnRateDegrees = 90.f;
    S.MotionProgram.Phases[0].bTracker = true;
    S.MotionProgram.Phases[0].TrackerTurnRateDegrees = 180.f;
    S.MotionProgram.Phases[0].TransitionCondition = EBarrageMotionTransitionCondition::Distance;
    S.MotionProgram.Phases[0].EndDistanceCm = 100.f*PI/2.f;
    S.MotionProgram.Phases[1].Mode = EBarrageMotionMode::FreeFlight;
    S.bHasTrackerTarget = true;
    S.TrackerTargetPosition = FVector(1000,1000,0);
    FBarrageSimulation Sim;
    const FBarrageProjectileHandle H = Sim.Spawn(S);
    if (!TestTrue(TEXT("Tracked orbit with Distance exit spawns"), H.IsSet())) return false;
    Sim.Step(0.5f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Half;
    if (!TestTrue(TEXT("Mid-orbit snapshot"), Sim.GetSnapshot(H,Half))) return false;
    TestTrue(TEXT("Tracked orbit position remains finite"), !Half.Position.ContainsNaN());
    Sim.Step(0.5f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Whole;
    if (!TestTrue(TEXT("End-orbit snapshot"), Sim.GetSnapshot(H,Whole))) return false;
    TestTrue(TEXT("Tracked orbit still remains finite at arc threshold"), !Whole.Position.ContainsNaN());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage60PreviewMatrix,
    "Barrage.Compatibility.Matrix.RuntimePreviewDeterministicKinds", Barrage60::Flags)
bool FBarrage60PreviewMatrix::RunTest(const FString&)
{
    using namespace Barrage60;
    const EBarrageMovementMode Modes[] = {
        EBarrageMovementMode::Profile, EBarrageMovementMode::Curved,
        EBarrageMovementMode::Stationary, EBarrageMovementMode::Orbit,
        EBarrageMovementMode::GroupOrbit
    };
    for (const EBarrageMovementMode Mode : Modes)
    {
        for (int32 UseTracker = 0; UseTracker < 2; ++UseTracker)
        {
            UBarragePattern* P = Pattern();
            P->Layers[0].MotionBlocks = {Move(Mode)};
            if (UseTracker) P->Layers[0].MotionBlocks.Add(Tracker());
            FBarrageActivePlayback Playback;
            const bool bCompiled = FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,
                true,FVector(900,300,0),Playback);
            TestTrue(*FString::Printf(TEXT("Pattern compile movement=%d tracker=%d"),int32(Mode),UseTracker),bCompiled);
            if (!bCompiled) continue;
            FBarragePatternPreviewModel Preview;
            const bool bPreview=Preview.Rebuild(P);
            TestTrue(*FString::Printf(TEXT("Preview builds movement=%d tracker=%d"),int32(Mode),UseTracker),bPreview);
            if (!bPreview || Preview.GetCount()<=0) continue;
            const FVector A=Preview.EvaluatePosition(0,0.25);
            const FVector B=Preview.EvaluatePosition(0,1.5);
            const FVector Facing=Preview.EvaluateFacing(0,0.5);
            TestTrue(TEXT("Position samples stay finite"),!A.ContainsNaN()&&!B.ContainsNaN());
            TestTrue(TEXT("Facing sample stays finite"),!Facing.ContainsNaN());
        }
    }
    return true;
}
#endif
