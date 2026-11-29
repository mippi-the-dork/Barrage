#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage66
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

FBarrageMotionBlock Movement(EBarrageMovementMode Mode)
{
    FBarrageMotionBlock Block;
    Block.BlockId = FGuid::NewGuid();
    Block.Kind = EBarrageMotionBlockKind::Movement;
    Block.Movement = Mode;
    Block.TurnRateDegrees = 90.f;
    if (Mode == EBarrageMovementMode::GroupOrbit)
        Block.GroupTravelVelocity = FVector(100.f, 0.f, 0.f);
    return Block;
}
FBarrageMotionBlock Transition(EBarrageMotionTransitionCondition Condition, EBarrageTransitionSpeedPolicy Policy)
{
    FBarrageMotionBlock Block;
    Block.BlockId = FGuid::NewGuid();
    Block.Kind = EBarrageMotionBlockKind::Transition;
    Block.TransitionCondition = Condition;
    Block.TransitionAgeSeconds = 1.f;
    Block.TransitionDistanceCm = 100.f;
    Block.ExitSpeedPolicy = Policy;
    Block.ExitCustomSpeedCmPerSecond = 250.f;
    return Block;
}
FBarrageMotionBlock Tracker()
{
    FBarrageMotionBlock Block;
    Block.BlockId = FGuid::NewGuid();
    Block.Kind = EBarrageMotionBlockKind::Tracker;
    Block.TrackerTurnRateDegrees = 90.f;
    return Block;
}
}

// Cross the existing 30 movement/condition/tracker cases with all three exit-speed
// policies. A speed policy must never change which authored stacks are legal.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage66SpeedPolicyMatrix,
    "Barrage.Compatibility.Matrix.SpeedPolicyAcrossMovementConditionTracker", Barrage66::Flags)
bool FBarrage66SpeedPolicyMatrix::RunTest(const FString&)
{
    using namespace Barrage66;
    const EBarrageMovementMode Modes[] = {
        EBarrageMovementMode::Profile, EBarrageMovementMode::Curved,
        EBarrageMovementMode::Stationary, EBarrageMovementMode::Orbit,
        EBarrageMovementMode::GroupOrbit
    };
    const EBarrageMotionTransitionCondition Conditions[] = {
        EBarrageMotionTransitionCondition::Age,
        EBarrageMotionTransitionCondition::Distance,
        EBarrageMotionTransitionCondition::NextEmission
    };
    const EBarrageTransitionSpeedPolicy Policies[] = {
        EBarrageTransitionSpeedPolicy::PreserveVelocity,
        EBarrageTransitionSpeedPolicy::ProfileSpeed,
        EBarrageTransitionSpeedPolicy::CustomSpeed
    };
    int32 Cases = 0;
    int32 Accepted = 0;
    int32 Rejected = 0;
    for (const EBarrageMovementMode Mode : Modes)
    for (const EBarrageMotionTransitionCondition Condition : Conditions)
    for (const bool bTracker : {false, true})
    for (const EBarrageTransitionSpeedPolicy Policy : Policies)
    {
        FBarragePatternLayer Layer;
        Layer.MotionBlocks.Add(Movement(Mode));
        if (bTracker) Layer.MotionBlocks.Add(Tracker());
        Layer.MotionBlocks.Add(Transition(Condition, Policy));
        Layer.MotionBlocks.Add(Movement(EBarrageMovementMode::Profile));
        FBarrageMotionProgram Program;
        FString Error;
        const bool bCompiled = FBarrageStackPrograms::CompileMotion(Layer, Program, &Error);
        const bool bExpected = !(Mode == EBarrageMovementMode::Stationary &&
            Condition == EBarrageMotionTransitionCondition::Distance) &&
            !(Mode == EBarrageMovementMode::GroupOrbit &&
            Condition == EBarrageMotionTransitionCondition::NextEmission);
        const FString Context = FString::Printf(TEXT("Mode=%d Condition=%d Tracker=%d Policy=%d"),
            int32(Mode), int32(Condition), int32(bTracker), int32(Policy));
        TestTrue(*FString::Printf(TEXT("%s compilation: %s"), *Context, *Error), bCompiled == bExpected);
        if (bCompiled)
        {
            ++Accepted;
            TestEqual(*FString::Printf(TEXT("%s phases"), *Context), int32(Program.NumPhases), 2);
            TestEqual(*FString::Printf(TEXT("%s exit policy"), *Context),
                int32(Program.Phases[0].ExitSpeedPolicy), int32(Policy));
            TestEqual(*FString::Printf(TEXT("%s custom cm/s"), *Context),
                Program.Phases[0].ExitCustomSpeedCmPerSecond, 250.f);
            TestEqual(*FString::Printf(TEXT("%s tracker ownership"), *Context),
                Program.Phases[0].bTracker, bTracker);
            TestEqual(*FString::Printf(TEXT("%s transition condition"), *Context),
                int32(Program.Phases[0].TransitionCondition), int32(Condition));
        }
        else ++Rejected;
        ++Cases;
    }
    TestEqual(TEXT("90 authoring combinations"), Cases, 90);
    TestEqual(TEXT("78 expected accepted combinations"), Accepted, 78);
    TestEqual(TEXT("12 expected rejected combinations"), Rejected, 12);
    return true;
}

// Validate that speed selections attach to the correct *outgoing* phases when
// several transitions coexist, including independent Orbit and Group Orbit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage66MultiPhasePolicies,
    "Barrage.Compatibility.Matrix.MultiPhaseExitSpeedOwnership", Barrage66::Flags)
bool FBarrage66MultiPhasePolicies::RunTest(const FString&)
{
    using namespace Barrage66;
    const EBarrageMovementMode FirstModes[] = {
        EBarrageMovementMode::Profile, EBarrageMovementMode::Curved,
        EBarrageMovementMode::Stationary, EBarrageMovementMode::Orbit,
        EBarrageMovementMode::GroupOrbit
    };
    const EBarrageTransitionSpeedPolicy Policies[] = {
        EBarrageTransitionSpeedPolicy::PreserveVelocity,
        EBarrageTransitionSpeedPolicy::ProfileSpeed,
        EBarrageTransitionSpeedPolicy::CustomSpeed
    };
    int32 Cases = 0;
    for (const EBarrageMovementMode First : FirstModes)
    for (const EBarrageTransitionSpeedPolicy SecondPolicy : Policies)
    {
        FBarragePatternLayer Layer;
        Layer.MotionBlocks = {
            Movement(First),
            Transition(EBarrageMotionTransitionCondition::Age, EBarrageTransitionSpeedPolicy::CustomSpeed),
            Movement(EBarrageMovementMode::Profile),
            Transition(EBarrageMotionTransitionCondition::Age, SecondPolicy),
            Movement(EBarrageMovementMode::Curved)
        };
        Layer.MotionBlocks[1].TransitionAgeSeconds = 0.5f;
        Layer.MotionBlocks[1].ExitCustomSpeedCmPerSecond = 175.f;
        Layer.MotionBlocks[3].TransitionAgeSeconds = 1.5f;
        Layer.MotionBlocks[3].ExitCustomSpeedCmPerSecond = 300.f;
        FBarrageMotionProgram Program;
        FString Error;
        const FString Context = FString::Printf(TEXT("Initial=%d, second policy=%d"), int32(First), int32(SecondPolicy));
        if (TestTrue(*FString::Printf(TEXT("%s compiles: %s"), *Context, *Error),
            FBarrageStackPrograms::CompileMotion(Layer, Program, &Error)))
        {
            TestEqual(*FString::Printf(TEXT("%s phases"), *Context), int32(Program.NumPhases), 3);
            TestEqual(*FString::Printf(TEXT("%s first policy"), *Context),
                int32(Program.Phases[0].ExitSpeedPolicy), int32(EBarrageTransitionSpeedPolicy::CustomSpeed));
            TestEqual(*FString::Printf(TEXT("%s first speed"), *Context),
                Program.Phases[0].ExitCustomSpeedCmPerSecond, 175.f);
            TestEqual(*FString::Printf(TEXT("%s second policy"), *Context),
                int32(Program.Phases[1].ExitSpeedPolicy), int32(SecondPolicy));
            TestEqual(*FString::Printf(TEXT("%s second speed"), *Context),
                Program.Phases[1].ExitCustomSpeedCmPerSecond, 300.f);
            TestTrue(*FString::Printf(TEXT("%s first boundary"), *Context),
                FMath::IsNearlyEqual(Program.Phases[0].EndAgeSeconds, 0.5f));
            TestTrue(*FString::Printf(TEXT("%s second boundary"), *Context),
                FMath::IsNearlyEqual(Program.Phases[1].EndAgeSeconds, 1.5f));
        }
        ++Cases;
    }
    TestEqual(TEXT("15 distinct three-phase stacks"), Cases, 15);
    return true;
}
#endif
