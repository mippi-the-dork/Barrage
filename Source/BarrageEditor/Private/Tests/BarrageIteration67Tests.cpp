#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"
#include "BarragePatternPreviewModel.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage67
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
FBarrageMotionBlock Move(EBarrageMovementMode Mode)
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid();
    B.Kind = EBarrageMotionBlockKind::Movement;
    B.Movement = Mode;
    B.TurnRateDegrees = 90.f;
    if (Mode == EBarrageMovementMode::GroupOrbit) B.GroupTravelVelocity = FVector(100, 0, 0);
    return B;
}
FBarrageMotionBlock Exit(EBarrageMotionTransitionCondition Condition, float Trigger,
    EBarrageTransitionSpeedPolicy Policy, float Speed)
{
    FBarrageMotionBlock B;
    B.BlockId = FGuid::NewGuid();
    B.Kind = EBarrageMotionBlockKind::Transition;
    B.TransitionCondition = Condition;
    B.TransitionAgeSeconds = Trigger;
    B.TransitionDistanceCm = Trigger;
    B.ExitSpeedPolicy = Policy;
    B.ExitCustomSpeedCmPerSecond = Speed;
    return B;
}
UBarragePattern* Pattern(int32 Count, bool bRing)
{
    UBarragePattern* P = NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile = NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed = 100.f;
    P->Projectile->Lifetime = 6.f;
    P->Projectile->GravityMode = EBarrageGravityMode::None;
    P->InitializeNewPattern();
    P->Layers[0].Settings.Count = Count;
    P->Layers[0].Settings.Formation = bRing ? EBarrageFormation::Ring : EBarrageFormation::Point;
    P->Layers[0].Settings.Radius = bRing ? 100.f : 0.f;
    P->Layers[0].FormationBlocks[0].Geometry = P->Layers[0].Settings;
    return P;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage67MultiBoundaryEvents,
    "Barrage.Compatibility.Preview.ThreePolicyBoundarySequence", Barrage67::Flags)
bool FBarrage67MultiBoundaryEvents::RunTest(const FString&)
{
    using namespace Barrage67;
    UBarragePattern* P = Pattern(1, false);
    P->Layers[0].MotionBlocks = {
        Move(EBarrageMovementMode::Profile),
        Exit(EBarrageMotionTransitionCondition::Age, .5f, EBarrageTransitionSpeedPolicy::CustomSpeed, 175.f),
        Move(EBarrageMovementMode::Curved),
        Exit(EBarrageMotionTransitionCondition::Age, 1.5f, EBarrageTransitionSpeedPolicy::ProfileSpeed, 100.f),
        Move(EBarrageMovementMode::Profile),
        Exit(EBarrageMotionTransitionCondition::Age, 2.5f, EBarrageTransitionSpeedPolicy::PreserveVelocity, 100.f),
        Move(EBarrageMovementMode::Curved)
    };
    FBarrageMotionProgram Program;
    if (!TestTrue(TEXT("Three-policy stack compiles"), FBarrageStackPrograms::CompileMotion(P->Layers[0], Program))) return false;
    TestEqual(TEXT("Four movement phases"), int32(Program.NumPhases), 4);
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Three-policy preview builds"), Preview.Rebuild(P))) return false;
    if (!TestEqual(TEXT("One preview projectile"), Preview.GetCount(), 1)) return false;
    const auto Events = Preview.EvaluateMotionEvents(0, 3.0);
    if (!TestEqual(TEXT("Three phase events"), Events.Num(), 3)) return false;
    const double Times[] = { .5, 1.5, 2.5 };
    for (int32 I = 0; I < 3; ++I)
    {
        TestEqual(*FString::Printf(TEXT("Boundary %d outgoing phase"), I), Events[I].FromPhase, I);
        TestEqual(*FString::Printf(TEXT("Boundary %d incoming phase"), I), Events[I].ToPhase, I + 1);
        TestTrue(*FString::Printf(TEXT("Boundary %d exact age"), I), FMath::IsNearlyEqual(Events[I].Time, Times[I], .002));
    }
    // Compare the two normalized policies on their subsequent straight/curved phase.
    const double Epsilon = .001;
    const double AfterFirst = (Preview.EvaluatePosition(0, .5 + Epsilon) - Preview.EvaluatePosition(0, .5)).Size() / Epsilon;
    const double AfterSecond = (Preview.EvaluatePosition(0, 1.5 + Epsilon) - Preview.EvaluatePosition(0, 1.5)).Size() / Epsilon;
    TestTrue(TEXT("Custom Speed handoff is 175 cm/s"), FMath::IsNearlyEqual(AfterFirst, 175., 1.));
    TestTrue(TEXT("Profile Speed handoff is 100 cm/s"), FMath::IsNearlyEqual(AfterSecond, 100., 1.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage67OrbitDistanceCustom,
    "Barrage.Compatibility.Preview.OrbitDistanceCustomSpeed", Barrage67::Flags)
bool FBarrage67OrbitDistanceCustom::RunTest(const FString&)
{
    using namespace Barrage67;
    UBarragePattern* P = Pattern(8, true);
    P->Layers[0].MotionBlocks = {
        Move(EBarrageMovementMode::Orbit),
        Exit(EBarrageMotionTransitionCondition::Distance, 100.f * PI * .5f, EBarrageTransitionSpeedPolicy::CustomSpeed, 250.f),
        Move(EBarrageMovementMode::Profile)
    };
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Orbit custom speed preview builds"), Preview.Rebuild(P))) return false;
    if (!TestEqual(TEXT("Eight orbit projectiles"), Preview.GetCount(), 8)) return false;
    for (int32 I = 0; I < Preview.GetCount(); ++I)
    {
        const auto Events = Preview.EvaluateMotionEvents(I, 2.0);
        if (!TestEqual(TEXT("One distance release"), Events.Num(), 1)) continue;
        TestEqual(TEXT("Distance condition"), int32(Events[0].Condition), int32(EBarrageMotionTransitionCondition::Distance));
        TestTrue(TEXT("Orbit distance boundary at one second"), FMath::IsNearlyEqual(Events[0].Time, 1.0, .002));
        const double T = Events[0].Time;
        const double Speed = (Preview.EvaluatePosition(I, T + .001) - Preview.EvaluatePosition(I, T)).Size() / .001;
        TestTrue(TEXT("250 cm/s following orbit distance release"), FMath::IsNearlyEqual(Speed, 250., 1.));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage67NextEmissionCustom,
    "Barrage.Compatibility.Preview.NextEmissionCustomSpeed", Barrage67::Flags)
bool FBarrage67NextEmissionCustom::RunTest(const FString&)
{
    using namespace Barrage67;
    UBarragePattern* P = Pattern(1, false);
    P->Layers[0].MotionBlocks = {
        Move(EBarrageMovementMode::Stationary),
        Exit(EBarrageMotionTransitionCondition::NextEmission, 0.f, EBarrageTransitionSpeedPolicy::CustomSpeed, 200.f),
        Move(EBarrageMovementMode::Profile)
    };
    FBarrageEmissionBlock Repeat;
    Repeat.BlockId = FGuid::NewGuid();
    Repeat.Kind = EBarrageEmissionBlockKind::Repeat;
    Repeat.RepeatCount = 3;
    Repeat.IntervalSeconds = .25f;
    P->Layers[0].EmissionBlocks.Add(Repeat);
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Next Emission custom preview builds"), Preview.Rebuild(P))) return false;
    if (!TestEqual(TEXT("Three scheduled projectiles"), Preview.GetCount(), 3)) return false;
    for (int32 I = 0; I < 3; ++I)
    {
        const auto Events = Preview.EvaluateMotionEvents(I, 1.5);
        if (I == 2)
        {
            TestEqual(TEXT("Final projectile has no fabricated future emission"), Events.Num(), 0);
            continue;
        }
        if (!TestEqual(TEXT("Earlier projectile receives next emission"), Events.Num(), 1)) continue;
        const double T = Events[0].Time;
        TestTrue(TEXT("Next emission timestamp"), FMath::IsNearlyEqual(T, (I + 1) * .25, .002));
        const double Speed = (Preview.EvaluatePosition(I, T + .001) - Preview.EvaluatePosition(I, T)).Size() / .001;
        TestTrue(TEXT("Custom next emission speed 200 cm/s"), FMath::IsNearlyEqual(Speed, 200., 1.));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage67TrackedGroupPolicy,
    "Barrage.Compatibility.Preview.GroupOrbitTrackedCustomRelease", Barrage67::Flags)
bool FBarrage67TrackedGroupPolicy::RunTest(const FString&)
{
    using namespace Barrage67;
    UBarragePattern* P = Pattern(8, true);
    FBarrageMotionBlock Tracker;
    Tracker.BlockId = FGuid::NewGuid();
    Tracker.Kind = EBarrageMotionBlockKind::Tracker;
    Tracker.TrackerTurnRateDegrees = 90.f;
    P->Layers[0].MotionBlocks = {
        Move(EBarrageMovementMode::GroupOrbit), Tracker,
        Exit(EBarrageMotionTransitionCondition::Age, 1.25f, EBarrageTransitionSpeedPolicy::CustomSpeed, 225.f),
        Move(EBarrageMovementMode::Profile)
    };
    FBarrageMotionProgram Program;
    if (!TestTrue(TEXT("Tracked group speed program compiles"),
        FBarrageStackPrograms::CompileMotion(P->Layers[0], Program))) return false;
    TestTrue(TEXT("Tracker is attached to outgoing Group Orbit phase"), Program.Phases[0].bTracker);
    TestEqual(TEXT("Exit policy remains Custom Speed"), int32(Program.Phases[0].ExitSpeedPolicy),
        int32(EBarrageTransitionSpeedPolicy::CustomSpeed));
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Group preview builds"), Preview.Rebuild(P))) return false;
    if (!TestEqual(TEXT("Eight tracked group shots"), Preview.GetCount(), 8)) return false;
    for (int32 I = 0; I < Preview.GetCount(); ++I)
    {
        const auto Events = Preview.EvaluateMotionEvents(I, 2.0);
        if (!TestEqual(TEXT("One Group Orbit age exit"), Events.Num(), 1)) continue;
        TestTrue(TEXT("Group Orbit releases at 1.25 seconds"), FMath::IsNearlyEqual(Events[0].Time, 1.25, .002));
        const double T = Events[0].Time;
        const double Speed = (Preview.EvaluatePosition(I, T + .001) - Preview.EvaluatePosition(I, T)).Size() / .001;
        TestTrue(TEXT("225 cm/s after tracked Group Orbit release"), FMath::IsNearlyEqual(Speed, 225., 1.));
    }
    return true;
}
#endif
