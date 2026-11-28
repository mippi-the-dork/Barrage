#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"
#include "BarragePlayback.h"
#include "BarrageSimulation.h"
#include "BarragePatternPreviewModel.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace BarrageIteration57
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
FBarrageMotionBlock Move(EBarrageMovementMode Movement, float Rate = 90.f)
{
    FBarrageMotionBlock Block;
    Block.BlockId = FGuid::NewGuid();
    Block.Kind = EBarrageMotionBlockKind::Movement;
    Block.Movement = Movement;
    Block.TurnRateDegrees = Rate;
    return Block;
}
FBarrageMotionBlock Age(float Time)
{
    FBarrageMotionBlock Block;
    Block.BlockId = FGuid::NewGuid();
    Block.Kind = EBarrageMotionBlockKind::Transition;
    Block.TransitionCondition = EBarrageMotionTransitionCondition::Age;
    Block.TransitionAgeSeconds = Time;
    return Block;
}
FBarrageMotionBlock Distance(float Cm)
{
    FBarrageMotionBlock Block = Age(0.f);
    Block.TransitionCondition = EBarrageMotionTransitionCondition::Distance;
    Block.TransitionDistanceCm = Cm;
    return Block;
}
FBarrageSpawnParams Params()
{
    FBarrageSpawnParams P;
    P.Position = FVector::ZeroVector;
    P.Velocity = FVector(100,0,0);
    P.MotionMode = EBarrageMotionMode::FreeFlight;
    P.OrbitAxis = FVector::UpVector;
    P.GravityMode = EBarrageGravityMode::None;
    P.ReleaseGravityMode = EBarrageGravityMode::None;
    P.Lifetime = 5.f;
    P.MotionProgram.NumPhases = 3;
    P.MotionProgram.Phases[0].Mode = EBarrageMotionMode::FreeFlight;
    P.MotionProgram.Phases[0].TransitionCondition = EBarrageMotionTransitionCondition::Age;
    P.MotionProgram.Phases[0].EndAgeSeconds = .5f;
    P.MotionProgram.Phases[1].Mode = EBarrageMotionMode::PrescribedOrbit;
    P.MotionProgram.Phases[1].TurnRateDegrees = 90.f;
    P.MotionProgram.Phases[1].TransitionCondition = EBarrageMotionTransitionCondition::Age;
    P.MotionProgram.Phases[1].EndAgeSeconds = 1.5f;
    P.MotionProgram.Phases[2].Mode = EBarrageMotionMode::FreeFlight;
    return P;
}
UBarragePattern* Pattern()
{
    UBarragePattern* P = NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile = NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed = 100.f;
    P->Projectile->Lifetime = 5.f;
    P->Projectile->GravityMode = EBarrageGravityMode::None;
    P->InitializeNewPattern();
    P->Layers[0].Settings.Count = 4;
    P->Layers[0].FormationBlocks[0].Geometry.Formation = EBarrageFormation::Ring;
    P->Layers[0].FormationBlocks[0].Geometry.Radius = 100.f;
    return P;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57MidStackCompilation,
    "Barrage.Blocks.Motion.MidStackOrbitCompilation", BarrageIteration57::Flags)
bool FBarrage57MidStackCompilation::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    UBarragePattern* P = Pattern();
    FBarrageMotionProgram Program;
    P->Layers[0].MotionBlocks = {Move(EBarrageMovementMode::Profile), Age(.5f), Move(EBarrageMovementMode::Orbit),
        Age(1.5f), Move(EBarrageMovementMode::Curved), Age(2.f), Move(EBarrageMovementMode::Orbit, -180.f),
        Age(2.5f), Move(EBarrageMovementMode::Stationary)};
    if (!TestTrue(TEXT("Two independent orbits compile in a five-phase stack"),
        FBarrageStackPrograms::CompileMotion(P->Layers[0], Program))) return false;
    TestEqual(TEXT("Five phases compiled"), int32(Program.NumPhases), 5);
    TestTrue(TEXT("Second phase is orbit"), Program.Phases[1].Mode == EBarrageMotionMode::PrescribedOrbit);
    TestTrue(TEXT("Fourth phase is orbit"), Program.Phases[3].Mode == EBarrageMotionMode::PrescribedOrbit);
    FBarrageActivePlayback Playback;
    TestTrue(TEXT("Pattern compiler accepts mid-stack orbit"),
        FBarragePatternCompiler::CompilePattern(P, FTransform::Identity, false, FVector::ZeroVector, Playback));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57MidStackBoundary,
    "Barrage.Blocks.Motion.MidStackOrbitExactBoundary", BarrageIteration57::Flags)
bool FBarrage57MidStackBoundary::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    const FBarrageSpawnParams P = Params();
    FBarrageSimulation Whole, Pieces;
    const auto A = Whole.Spawn(P), B = Pieces.Spawn(P);
    if (!TestTrue(TEXT("Native mid-stack orbit accepts spawn"), A.IsSet() && B.IsSet())) return false;
    Whole.Step(.75f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    Pieces.Step(.5f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    Pieces.Step(.25f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot X, Y;
    if (!TestTrue(TEXT("Both samples available"), Whole.GetSnapshot(A,X) && Pieces.GetSnapshot(B,Y))) return false;
    const double Omega = FMath::DegreesToRadians(90.0);
    const FVector EnterPosition(50,0,0);
    const FVector Relative = FVector::CrossProduct(P.Velocity, FVector::UpVector) / Omega;
    const FVector Center = EnterPosition - Relative;
    const FVector Rotated = FQuat(FVector::UpVector, Omega * .25).RotateVector(Relative);
    const FVector ExpectedPosition = Center + Rotated;
    const FVector ExpectedVelocity = FVector::CrossProduct(FVector::UpVector, Rotated) * Omega;
    TestTrue(TEXT("Orbit enters without a position jump"), X.Position.Equals(ExpectedPosition,.025));
    TestTrue(TEXT("Orbit preserves entry tangent velocity"), X.Velocity.Equals(ExpectedVelocity,.025));
    TestTrue(TEXT("Full and partitioned steps agree"), X.Position.Equals(Y.Position,.025) && X.Velocity.Equals(Y.Velocity,.025));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57MidStackRelease,
    "Barrage.Blocks.Motion.MidStackOrbitReleasesTangentially", BarrageIteration57::Flags)
bool FBarrage57MidStackRelease::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    const FBarrageSpawnParams P = Params();
    FBarrageSimulation Whole, Pieces;
    const auto A = Whole.Spawn(P), B = Pieces.Spawn(P);
    if (!TestTrue(TEXT("Both release sources spawn"), A.IsSet() && B.IsSet())) return false;
    Whole.Step(1.75f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    Pieces.Step(.5f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    Pieces.Step(1.f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    Pieces.Step(.25f, FVector::ZeroVector, FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot X, Y;
    if (!TestTrue(TEXT("Release snapshots"), Whole.GetSnapshot(A,X) && Pieces.GetSnapshot(B,Y))) return false;
    const double Omega = FMath::DegreesToRadians(90.0);
    const FVector Relative = FVector::CrossProduct(P.Velocity,FVector::UpVector) / Omega;
    const FVector Rotated = FQuat(FVector::UpVector, Omega).RotateVector(Relative);
    const FVector End = FVector(50,0,0) - Relative + Rotated;
    const FVector Tangent = FVector::CrossProduct(FVector::UpVector, Rotated)*Omega;
    TestTrue(TEXT("Orbit exits at tangent, then flies normally"),X.Position.Equals(End+Tangent*.25,.03));
    TestTrue(TEXT("Release velocity remains tangent"),X.Velocity.Equals(Tangent,.03));
    TestTrue(TEXT("Release is frame-partition invariant"),X.Position.Equals(Y.Position,.03));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57Reentry,
    "Barrage.Blocks.Motion.IndependentOrbitReentry", BarrageIteration57::Flags)
bool FBarrage57Reentry::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    FBarrageSpawnParams P = Params();
    P.MotionProgram.NumPhases = 5;
    P.MotionProgram.Phases[2].TransitionCondition = EBarrageMotionTransitionCondition::Age;
    P.MotionProgram.Phases[2].EndAgeSeconds = 2.f;
    P.MotionProgram.Phases[3].Mode = EBarrageMotionMode::PrescribedOrbit;
    P.MotionProgram.Phases[3].TurnRateDegrees = -180.f;
    P.MotionProgram.Phases[3].TransitionCondition = EBarrageMotionTransitionCondition::Age;
    P.MotionProgram.Phases[3].EndAgeSeconds = 2.5f;
    P.MotionProgram.Phases[4].Mode = EBarrageMotionMode::FreeFlight;
    FBarrageSimulation Whole, Pieces;
    const auto A = Whole.Spawn(P), B = Pieces.Spawn(P);
    if (!TestTrue(TEXT("Multiple independent orbit phases spawn"),A.IsSet()&&B.IsSet()))return false;
    Whole.Step(2.75f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    for(int32 I=0;I<11;++I) Pieces.Step(.25f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot X,Y;
    if(!TestTrue(TEXT("Reentry snapshots"),Whole.GetSnapshot(A,X)&&Pieces.GetSnapshot(B,Y)))return false;
    TestTrue(TEXT("Reentering orbit is deterministic across step sizes"),X.Position.Equals(Y.Position,.04)&&X.Velocity.Equals(Y.Velocity,.04));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57OrbitValidation,
    "Barrage.Blocks.Motion.ReentryRequiresAgeExit", BarrageIteration57::Flags)
bool FBarrage57OrbitValidation::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    UBarragePattern* P=Pattern();FBarrageMotionProgram Program;
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Profile),Age(.5f),Move(EBarrageMovementMode::Orbit),
        Distance(100.f),Move(EBarrageMovementMode::Profile)};
    TestTrue(TEXT("Independent Orbit supports arc-length Distance exits"),FBarrageStackPrograms::CompileMotion(P->Layers[0],Program));
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Profile),Age(.5f),Move(EBarrageMovementMode::GroupOrbit)};
    TestTrue(TEXT("Group Orbit can establish shared membership mid-stack"),FBarrageStackPrograms::CompileMotion(P->Layers[0],Program));
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Profile),Age(.5f),Move(EBarrageMovementMode::Orbit,0.f)};
    TestTrue(TEXT("Zero-turn independent orbit is well-defined"),FBarrageStackPrograms::CompileMotion(P->Layers[0],Program));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57PreviewParity,
    "Barrage.Editor.Preview.MidStackOrbitRuntimeParity", BarrageIteration57::Flags)
bool FBarrage57PreviewParity::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    UBarragePattern* P = Pattern();
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Profile),Age(.5f),Move(EBarrageMovementMode::Orbit),
        Age(1.5f),Move(EBarrageMovementMode::Profile),Age(2.f),Move(EBarrageMovementMode::Orbit,-90.f),
        Age(2.5f),Move(EBarrageMovementMode::Profile)};
    FBarrageActivePlayback Playback;
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Mid-stack orbit compiles"),
        FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,false,FVector::ZeroVector,Playback)) ||
        !TestTrue(TEXT("Mid-stack orbit preview builds"),Preview.Rebuild(P)))return false;
    FBarrageSimulation Sim;
    for(const FBarrageScheduledShot& Shot:Playback.Shots)
    {
        FBarrageSpawnParams Spawn;
        Spawn.Position=Shot.WorldPosition;
        Spawn.Velocity=Shot.WorldDirection*Shot.Profile->Speed;
        Spawn.OrbitCenter=Shot.OrbitCenter;
        Spawn.OrbitAxis=Shot.OrbitAxis;
        Spawn.OrbitDegreesPerSecond=Shot.OrbitDegreesPerSecond;
        Spawn.MotionMode=EBarrageMotionMode::FreeFlight;
        Spawn.MotionProgram=Shot.MotionProgram;
        Spawn.Lifetime=Shot.Profile->Lifetime;
        Spawn.GravityMode=EBarrageGravityMode::None;
        Spawn.ReleaseGravityMode=EBarrageGravityMode::None;
        if(!TestTrue(TEXT("Runtime shot spawn"),Sim.Spawn(Spawn).IsSet()))return false;
    }
    Sim.Step(2.8f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    for(int32 I=0;I<Playback.Shots.Num();++I)
        TestTrue(TEXT("Repeated-orbit Travel Preview parity"),Sim.GetPositionAt(I).Equals(Preview.EvaluatePosition(I,2.8),.3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57GroupToIndependentOrbit,
    "Barrage.Blocks.Motion.GroupToIndependentOrbitBoundary", BarrageIteration57::Flags)
bool FBarrage57GroupToIndependentOrbit::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    FBarrageSpawnParams P = Params();
    P.Position = FVector(100,0,0);
    P.Velocity = FVector::ZeroVector;
    P.bGroupOrbit = true;
    P.GroupCenter = FVector::ZeroVector;
    P.GroupTravelVelocity = FVector::ZeroVector;
    P.GroupTurnRateDegrees = 90.f;
    P.GroupReleaseSeconds = .5f;
    P.MotionProgram.Phases[0].Mode = EBarrageMotionMode::FreeFlight;
    P.MotionProgram.Phases[1].TurnRateDegrees = 180.f;
    P.MotionProgram.Phases[1].EndAgeSeconds = 1.f;
    FBarrageSimulation Whole, Pieces;
    const auto A=Whole.Spawn(P),B=Pieces.Spawn(P);
    if (!TestTrue(TEXT("Group Orbit can release into independently anchored Orbit"),A.IsSet()&&B.IsSet()))return false;
    Whole.Step(.75f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    Pieces.Step(.5f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    Pieces.Step(.25f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot X,Y;
    if(!TestTrue(TEXT("Both group release snapshots available"),Whole.GetSnapshot(A,X)&&Pieces.GetSnapshot(B,Y)))return false;
    TestTrue(TEXT("Group-to-individual handoff preserves continuity across frame partitions"),
        X.Position.Equals(Y.Position,.03)&&X.Velocity.Equals(Y.Velocity,.03));
    TestTrue(TEXT("Independent orbit continues moving after group release"),X.Position.Size()>50.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage57ZeroTurnOrbit,
    "Barrage.Blocks.Motion.ZeroTurnOrbitHoldAndResume", BarrageIteration57::Flags)
bool FBarrage57ZeroTurnOrbit::RunTest(const FString&)
{
    using namespace BarrageIteration57;
    FBarrageSpawnParams P=Params();
    P.MotionProgram.Phases[1].TurnRateDegrees=0.f;
    FBarrageSimulation Sim;
    const auto H=Sim.Spawn(P);
    if(!TestTrue(TEXT("Zero-rate orbit spawns"),H.IsSet()))return false;
    Sim.Step(.75f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Held;
    if(!TestTrue(TEXT("Hold snapshot"),Sim.GetSnapshot(H,Held)))return false;
    TestTrue(TEXT("Zero turn rate means no translation after entry"),Held.Position.Equals(FVector(50,0,0),.01));
    TestTrue(TEXT("Zero turn rate zeroes tangent"),Held.Velocity.IsNearlyZero());
    Sim.Step(1.f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Resumed;
    if(!TestTrue(TEXT("Resume snapshot"),Sim.GetSnapshot(H,Resumed)))return false;
    TestTrue(TEXT("Profile resumes using authored launch velocity"),Resumed.Position.X>50.f&&Resumed.Velocity.X>0.f);
    return true;
}
#endif
