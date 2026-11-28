#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"
#include "BarrageSimulation.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage62
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
FBarrageSpawnParams Orbit(float ProfileSpeed, EBarrageTransitionSpeedPolicy Policy, float CustomSpeed = 0.f)
{
    FBarrageSpawnParams S;
    S.Position = FVector(100,0,0);
    S.OrbitCenter = FVector::ZeroVector;
    S.OrbitAxis = FVector::UpVector;
    S.OrbitDegreesPerSecond = 90.f;
    S.Velocity = FVector(0,ProfileSpeed,0);
    S.TransitionLaunchVelocity = FVector(0,ProfileSpeed,0);
    S.MotionMode = EBarrageMotionMode::PrescribedOrbit;
    S.Lifetime = 5.f;
    S.GravityMode = EBarrageGravityMode::None;
    S.ReleaseGravityMode = EBarrageGravityMode::None;
    S.MotionProgram.NumPhases = 2;
    S.MotionProgram.Phases[0].Mode = EBarrageMotionMode::PrescribedOrbit;
    S.MotionProgram.Phases[0].TurnRateDegrees = 90.f;
    S.MotionProgram.Phases[0].EndAgeSeconds = 1.f;
    S.MotionProgram.Phases[0].ExitSpeedPolicy = Policy;
    S.MotionProgram.Phases[0].ExitCustomSpeedCmPerSecond = CustomSpeed;
    S.MotionProgram.Phases[1].Mode = EBarrageMotionMode::FreeFlight;
    return S;
}
FBarrageMotionBlock Move()
{
    FBarrageMotionBlock B; B.BlockId = FGuid::NewGuid();
    B.Kind = EBarrageMotionBlockKind::Movement; B.Movement = EBarrageMovementMode::Orbit;
    return B;
}
FBarrageMotionBlock Transition(EBarrageTransitionSpeedPolicy Policy, float Custom=125.f)
{
    FBarrageMotionBlock B; B.BlockId = FGuid::NewGuid();
    B.Kind = EBarrageMotionBlockKind::Transition; B.ExitSpeedPolicy=Policy;
    B.ExitCustomSpeedCmPerSecond=Custom; B.TransitionAgeSeconds=1.f;
    return B;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage62ExitPolicyCompiler,
    "Barrage.Compatibility.SpeedPolicy.CompiledContracts", Barrage62::Flags)
bool FBarrage62ExitPolicyCompiler::RunTest(const FString&)
{
    using namespace Barrage62;
    for (const EBarrageTransitionSpeedPolicy Policy :
        {EBarrageTransitionSpeedPolicy::PreserveVelocity,
         EBarrageTransitionSpeedPolicy::ProfileSpeed,
         EBarrageTransitionSpeedPolicy::CustomSpeed})
    {
        FBarragePatternLayer Layer;
        FBarrageMotionBlock Next=Move(); Next.Movement=EBarrageMovementMode::Profile;
        Layer.MotionBlocks={Move(),Transition(Policy),Next};
        FBarrageMotionProgram Program;
        TestTrue(TEXT("All three speed policies compile"), FBarrageStackPrograms::CompileMotion(Layer,Program));
        TestEqual(TEXT("Exit policy survives compilation"), int32(Program.Phases[0].ExitSpeedPolicy),int32(Policy));
        TestEqual(TEXT("Custom speed survives compilation"),Program.Phases[0].ExitCustomSpeedCmPerSecond,125.f);
    }
    FBarragePatternLayer Invalid;
    FBarrageMotionBlock Next=Move(); Next.Movement=EBarrageMovementMode::Profile;
    Invalid.MotionBlocks={Move(),Transition(EBarrageTransitionSpeedPolicy::CustomSpeed,-1.f),Next};
    FBarrageMotionProgram Program;
    TestFalse(TEXT("Negative authored speed must fail"),FBarrageStackPrograms::CompileMotion(Invalid,Program));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage62ExitPolicyMath,
    "Barrage.Compatibility.SpeedPolicy.DirectionAndMagnitude", Barrage62::Flags)
bool FBarrage62ExitPolicyMath::RunTest(const FString&)
{
    const FVector V(200.f,-100.f,50.f);
    const FVector A=BarrageApplyExitSpeedPolicy(V,FVector::ForwardVector,
        EBarrageTransitionSpeedPolicy::ProfileSpeed,100.f,40.f);
    const FVector B=BarrageApplyExitSpeedPolicy(V,FVector::ForwardVector,
        EBarrageTransitionSpeedPolicy::CustomSpeed,100.f,40.f);
    TestTrue(TEXT("Profile preserves direction"),A.GetSafeNormal().Equals(V.GetSafeNormal(),.0001));
    TestTrue(TEXT("Custom preserves direction"),B.GetSafeNormal().Equals(V.GetSafeNormal(),.0001));
    TestTrue(TEXT("Profile normalizes to profile speed"),FMath::IsNearlyEqual(A.Size(),100.f,.001f));
    TestTrue(TEXT("Custom normalizes to authored speed"),FMath::IsNearlyEqual(B.Size(),40.f,.001f));
    TestTrue(TEXT("Legacy preserve unchanged"),BarrageApplyExitSpeedPolicy(V,FVector::ForwardVector,
        EBarrageTransitionSpeedPolicy::PreserveVelocity,100.f,40.f).Equals(V));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage62OrbitExitRuntime,
    "Barrage.Compatibility.SpeedPolicy.OrbitRuntimeRelease", Barrage62::Flags)
bool FBarrage62OrbitExitRuntime::RunTest(const FString&)
{
    for (const EBarrageTransitionSpeedPolicy Policy :
        {EBarrageTransitionSpeedPolicy::PreserveVelocity,
         EBarrageTransitionSpeedPolicy::ProfileSpeed,
         EBarrageTransitionSpeedPolicy::CustomSpeed})
    {
        FBarrageSimulation Sim;
        const FBarrageProjectileHandle H=Sim.Spawn(Barrage62::Orbit(100.f,Policy,60.f));
        if (!TestTrue(TEXT("Orbit spawns"),H.IsSet())) return false;
        Sim.Step(1.f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
        FBarrageProjectileSnapshot Snap;
        if (!TestTrue(TEXT("Orbit releases"),Sim.GetSnapshot(H,Snap))) return false;
        const float Expected=Policy==EBarrageTransitionSpeedPolicy::PreserveVelocity ? 100.f*PI*.5f
            : Policy==EBarrageTransitionSpeedPolicy::ProfileSpeed ? 100.f : 60.f;
        TestTrue(TEXT("Exit velocity is normalized at exact boundary"),FMath::IsNearlyEqual(Snap.Velocity.Size(),Expected,.2f));
        TestTrue(TEXT("Tangent direction preserved"),Snap.Velocity.GetSafeNormal().Equals(FVector(-1,0,0),.005));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage62GroupReleaseRuntime,
    "Barrage.Compatibility.SpeedPolicy.GroupOrbitRuntimeRelease", Barrage62::Flags)
bool FBarrage62GroupReleaseRuntime::RunTest(const FString&)
{
    FBarrageSpawnParams S;
    S.Position=FVector(100,0,0);
    S.GroupCenter=FVector::ZeroVector;
    S.GroupTravelVelocity=FVector(100,0,0);
    S.GroupTurnRateDegrees=90.f;
    S.GroupReleaseSeconds=.5f;
    S.OrbitAxis=FVector::UpVector;
    S.TransitionLaunchVelocity=FVector(100,0,0);
    S.Lifetime=5.f;
    S.bGroupOrbit=true;
    S.ReleaseGravityMode=EBarrageGravityMode::None;
    S.MotionProgram.NumPhases=2;
    S.MotionProgram.Phases[0].bGroupOrbit=true;
    S.MotionProgram.Phases[0].TurnRateDegrees=90.f;
    S.MotionProgram.Phases[0].EndAgeSeconds=.5f;
    S.MotionProgram.Phases[0].ExitSpeedPolicy=EBarrageTransitionSpeedPolicy::ProfileSpeed;
    S.MotionProgram.Phases[1].Mode=EBarrageMotionMode::FreeFlight;
    FBarrageSimulation Sim;
    const FBarrageProjectileHandle H=Sim.Spawn(S);
    if (!TestTrue(TEXT("Moving Group Orbit shot spawns"),H.IsSet())) return false;
    Sim.Step(.5f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Snap;
    if (!TestTrue(TEXT("Group Orbit release snapshot"),Sim.GetSnapshot(H,Snap))) return false;
    TestTrue(TEXT("Moving center + tangent is normalized to profile speed"),
        FMath::IsNearlyEqual(Snap.Velocity.Size(),100.f,.2f));
    TestTrue(TEXT("Group release has a finite direction"),!Snap.Velocity.ContainsNaN());
    return true;
}
#endif
