#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarrageStackPrograms.h"
#include "BarragePlayback.h"
#include "BarrageSimulation.h"
#include "BarragePatternPreviewModel.h"
#include "BarrageAuthoringInteraction.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage59
{
constexpr EAutomationTestFlags Flags=EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter;
FBarrageMotionBlock Move(EBarrageMovementMode Mode, float Rate=90.f)
{
    FBarrageMotionBlock B;B.BlockId=FGuid::NewGuid();B.Movement=Mode;B.TurnRateDegrees=Rate;
    return B;
}
FBarrageMotionBlock Age(float Sec)
{
    FBarrageMotionBlock B;B.BlockId=FGuid::NewGuid();B.Kind=EBarrageMotionBlockKind::Transition;
    B.TransitionCondition=EBarrageMotionTransitionCondition::Age;B.TransitionAgeSeconds=Sec;return B;
}
FBarrageMotionBlock Distance(float Cm)
{
    FBarrageMotionBlock B=Age(0);B.TransitionCondition=EBarrageMotionTransitionCondition::Distance;
    B.TransitionDistanceCm=Cm;return B;
}
FBarrageMotionBlock Tracker()
{
    FBarrageMotionBlock B;B.BlockId=FGuid::NewGuid();B.Kind=EBarrageMotionBlockKind::Tracker;
    B.TrackerTurnRateDegrees=90.f;return B;
}
UBarragePattern* Pattern(int32 Count=4)
{
    UBarragePattern* P=NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile=NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed=100.f;P->Projectile->Lifetime=5.f;
    P->Projectile->GravityMode=EBarrageGravityMode::None;
    P->InitializeNewPattern();
    P->Layers[0].Settings.Count=Count;
    P->Layers[0].FormationBlocks[0].Geometry.Formation=EBarrageFormation::Ring;
    P->Layers[0].FormationBlocks[0].Geometry.Radius=100.f;
    return P;
}
FBarrageSpawnParams OrbitParams()
{
    FBarrageSpawnParams P;
    P.Position=FVector(100,0,0);P.OrbitCenter=FVector::ZeroVector;
    P.Velocity=FVector(0,100*PI/2,0);P.OrbitAxis=FVector::UpVector;
    P.OrbitDegreesPerSecond=90.f;P.MotionMode=EBarrageMotionMode::PrescribedOrbit;
    P.Lifetime=5.f;P.GravityMode=EBarrageGravityMode::None;
    P.ReleaseGravityMode=EBarrageGravityMode::None;
    P.MotionProgram.NumPhases=2;P.MotionProgram.bTracksDistance=true;
    P.MotionProgram.Phases[0].Mode=EBarrageMotionMode::PrescribedOrbit;
    P.MotionProgram.Phases[0].TurnRateDegrees=90.f;
    P.MotionProgram.Phases[0].TransitionCondition=EBarrageMotionTransitionCondition::Distance;
    P.MotionProgram.Phases[0].EndDistanceCm=100.f*PI/4;
    P.MotionProgram.Phases[1].Mode=EBarrageMotionMode::FreeFlight;
    return P;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59OrbitArcDistance,
 "Barrage.Compatibility.Orbit.ArcLengthDistanceExit",Barrage59::Flags)
bool FBarrage59OrbitArcDistance::RunTest(const FString&)
{
    using namespace Barrage59;
    UBarragePattern* P=Pattern();P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Orbit),Distance(100.f*PI/4),Move(EBarrageMovementMode::Profile)};
    FBarrageMotionProgram Program;
    if(!TestTrue(TEXT("Orbit Distance compiles"),FBarrageStackPrograms::CompileMotion(P->Layers[0],Program)))return false;
    FBarrageSimulation Whole,Split;const FBarrageSpawnParams Spawn=OrbitParams();
    const auto A=Whole.Spawn(Spawn),B=Split.Spawn(Spawn);
    if(!TestTrue(TEXT("Native distance orbit accepted"),A.IsSet()&&B.IsSet()))return false;
    Whole.Step(.75f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    Split.Step(.5f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    Split.Step(.25f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot X,Y;
    if(!TestTrue(TEXT("Snapshots available"),Whole.GetSnapshot(A,X)&&Split.GetSnapshot(B,Y)))return false;
    const FVector Boundary(100.*FMath::Cos(PI/4),100.*FMath::Sin(PI/4),0);
    const FVector Tangent(-100.*PI/2*FMath::Sin(PI/4),100.*PI/2*FMath::Cos(PI/4),0);
    TestTrue(TEXT("Orbit covers arc then tangential free flight"),X.Position.Equals(Boundary+Tangent*.25,.1));
    TestTrue(TEXT("One step and two steps agree"),X.Position.Equals(Y.Position,.05));
    FBarragePatternPreviewModel Preview;
    if(TestTrue(TEXT("Distance Orbit preview builds"),Preview.Rebuild(P)) && Preview.GetCount()>0)
        TestTrue(TEXT("Preview distance trajectory finite"),!Preview.EvaluatePosition(0,.75).ContainsNaN());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59GroupSharedDistance,
 "Barrage.Compatibility.GroupOrbit.SharedDistanceRelease",Barrage59::Flags)
bool FBarrage59GroupSharedDistance::RunTest(const FString&)
{
    using namespace Barrage59;
    UBarragePattern* P=Pattern(8);
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::GroupOrbit),Distance(100.f*PI/2),Move(EBarrageMovementMode::Profile)};
    FBarrageActivePlayback Out;
    if(!TestTrue(TEXT("Group Orbit Distance playback compiles"),
        FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,false,FVector::ZeroVector,Out)))return false;
    if(!TestEqual(TEXT("Eight generated members"),Out.Shots.Num(),8))return false;
    const float Release=Out.Shots[0].GroupReleaseSeconds;
    TestTrue(TEXT("Shared radius generates one-second release"),FMath::IsNearlyEqual(Release,1.f,.02f));
    for(const FBarrageScheduledShot& Shot:Out.Shots)
    {
        TestTrue(TEXT("Release clock shared across group"),FMath::IsNearlyEqual(Shot.GroupReleaseSeconds,Release,.0001f));
        TestTrue(TEXT("Shared radius is valid"),Shot.GroupReferenceRadiusCm>99.f);
    }
    FBarragePatternPreviewModel Preview;
    TestTrue(TEXT("Preview accepts shared Distance release"),Preview.Rebuild(P));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59StationaryAutoAge,
 "Barrage.Editor.UX.StationaryAutoNormalizesDistance",Barrage59::Flags)
bool FBarrage59StationaryAutoAge::RunTest(const FString&)
{
    using namespace Barrage59;
    FBarragePatternLayer L;const auto Phase=Move(EBarrageMovementMode::Profile);
    auto Boundary=Distance(100);Boundary.TransitionAgeSeconds=2.f;
    L.MotionBlocks={Phase,Boundary,Move(EBarrageMovementMode::Profile)};
    TestTrue(TEXT("Authoring helper accepts Stationary"),
        FBarrageAuthoringInteraction::SetMovementForPhase(L,Phase.BlockId,EBarrageMovementMode::Stationary));
    TestTrue(TEXT("Transition switches to Projectile Age"),L.MotionBlocks[1].TransitionCondition==EBarrageMotionTransitionCondition::Age);
    TestTrue(TEXT("Previously authored Age remains"),FMath::IsNearlyEqual(L.MotionBlocks[1].TransitionAgeSeconds,2.f));
    FBarrageMotionProgram Program;
    TestTrue(TEXT("Auto-normalized stack compiles"),FBarrageStackPrograms::CompileMotion(L,Program));
    L.MotionBlocks[1].TransitionCondition=EBarrageMotionTransitionCondition::Distance;
    TestFalse(TEXT("Native validation still rejects unreachable stationary distance"),
        FBarrageStackPrograms::CompileMotion(L,Program));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59OrbitCenterTracker,
 "Barrage.Compatibility.Orbit.TrackerSteersCenter",Barrage59::Flags)
bool FBarrage59OrbitCenterTracker::RunTest(const FString&)
{
    using namespace Barrage59;
    UBarragePattern* P=Pattern();
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Orbit),Tracker(),Age(2.f),Move(EBarrageMovementMode::Profile)};
    FBarrageMotionProgram Compiled;
    TestTrue(TEXT("Orbit + Tracker compiles"),FBarrageStackPrograms::CompileMotion(P->Layers[0],Compiled));
    FBarrageSpawnParams Tracked=OrbitParams();
    Tracked.MotionProgram.NumPhases=1;
    Tracked.MotionProgram.bTracksDistance=false;
    Tracked.MotionProgram.Phases[0].bTracker=true;
    Tracked.MotionProgram.Phases[0].TrackerTurnRateDegrees=90.f;
    Tracked.bHasTrackerTarget=true;Tracked.TrackerTargetPosition=FVector(1000,0,0);
    FBarrageSpawnParams Untracked=Tracked;Untracked.MotionProgram.Phases[0].bTracker=false;
    FBarrageSimulation A,B;
    const auto H1=A.Spawn(Tracked),H2=B.Spawn(Untracked);
    if(!TestTrue(TEXT("Both native orbits spawn"),H1.IsSet()&&H2.IsSet()))return false;
    for(int32 I=0;I<30;++I)
    {
        A.Step(1.f/60.f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
        B.Step(1.f/60.f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    }
    FBarrageProjectileSnapshot S1,S2;
    if(!TestTrue(TEXT("Both snapshots available"),A.GetSnapshot(H1,S1)&&B.GetSnapshot(H2,S2)))return false;
    TestTrue(TEXT("Orbit Tracker moves orbital center, not just tangent"),(S1.Position-S2.Position).Size()>1.f);
    TestTrue(TEXT("Steered orbital position finite"),!S1.Position.ContainsNaN());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59GroupEntry,
 "Barrage.Compatibility.GroupOrbit.MidStackEntryContinuity",Barrage59::Flags)
bool FBarrage59GroupEntry::RunTest(const FString&)
{
    using namespace Barrage59;
    UBarragePattern* P=Pattern(4);
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Profile),Age(.5f),Move(EBarrageMovementMode::GroupOrbit),Age(1.5f),Move(EBarrageMovementMode::Profile)};
    FBarrageActivePlayback Out;
    if(!TestTrue(TEXT("Playback accepts later Group Orbit"),
        FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,false,FVector::ZeroVector,Out)))return false;
    if(!TestTrue(TEXT("Later Group Orbit carries stable identity"),!Out.Shots.IsEmpty()&&Out.Shots[0].GroupIdentity!=INDEX_NONE))return false;
    FBarragePatternPreviewModel Preview;
    if(!TestTrue(TEXT("Preview accepts later shared group"),Preview.Rebuild(P))||Preview.GetCount()==0)return false;
    const FVector Before=Preview.EvaluatePosition(0,.4999);
    const FVector After=Preview.EvaluatePosition(0,.5001);
    TestTrue(TEXT("Entering shared group does not teleport"),(Before-After).Size()<1.f);
    TestTrue(TEXT("Later group path remains finite"),!Preview.EvaluatePosition(0,1.25).ContainsNaN());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59GroupEntryValidation,
 "Barrage.Compatibility.GroupOrbit.ReentryRequiresSharedAge",Barrage59::Flags)
bool FBarrage59GroupEntryValidation::RunTest(const FString&)
{
    using namespace Barrage59;
    FBarragePatternLayer L;
    L.MotionBlocks={Move(EBarrageMovementMode::Profile),Distance(100),Move(EBarrageMovementMode::GroupOrbit)};
    FBarrageMotionProgram Program;
    TestFalse(TEXT("Per-projectile distance cannot trigger a simultaneous group entry"),FBarrageStackPrograms::CompileMotion(L,Program));
    L.MotionBlocks[1]=Age(.5f);
    TestTrue(TEXT("Age makes group entry deterministic"),FBarrageStackPrograms::CompileMotion(L,Program));
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59NextEmission,
 "Barrage.Compatibility.Events.NextEmissionPreviewRuntime",Barrage59::Flags)
bool FBarrage59NextEmission::RunTest(const FString&)
{
    using namespace Barrage59;
    UBarragePattern* P=Pattern(3);
    FBarrageEmissionBlock Stagger;
    Stagger.BlockId=FGuid::NewGuid();Stagger.Kind=EBarrageEmissionBlockKind::Stagger;
    Stagger.IntervalSeconds=.25f;
    P->Layers[0].EmissionBlocks.Add(Stagger);
    auto Event=Age(0.f);Event.TransitionCondition=EBarrageMotionTransitionCondition::NextEmission;
    P->Layers[0].MotionBlocks={Move(EBarrageMovementMode::Stationary),Event,Move(EBarrageMovementMode::Profile)};
    FBarrageMotionProgram Program;
    if(!TestTrue(TEXT("Next Emission condition compiles"),FBarrageStackPrograms::CompileMotion(P->Layers[0],Program)))return false;
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Next Emission schedule resolves"),
        FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,false,FVector::ZeroVector,Playback)))return false;
    if(!TestTrue(TEXT("At least three staggered shots"),Playback.Shots.Num()>=3))return false;
    const auto& First=Playback.Shots[0];
    const double Gap=Playback.Shots[1].FireTime-First.FireTime;
    TestTrue(TEXT("First shot releases at next emission"),Gap>0 &&
        FMath::IsNearlyEqual(First.MotionProgram.Phases[0].EndAgeSeconds,Gap,.001));
    TestTrue(TEXT("Last shot without a future event remains in its phase"),
        Playback.Shots.Last().MotionProgram.Phases[0].EndAgeSeconds>1.e20f);
    FBarragePatternPreviewModel Preview;
    if(TestTrue(TEXT("Emission event has deterministic preview"),Preview.Rebuild(P)))
    {
        const FVector Before=Preview.EvaluatePosition(0,First.FireTime+.05);
        const FVector After=Preview.EvaluatePosition(0,First.FireTime+Gap+.2);
        TestTrue(TEXT("First shot begins moving after the next emission"),(Before-After).Size()>1.f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage59GroupNativeReentry,
 "Barrage.Compatibility.GroupOrbit.NativeReentryAndRelease",Barrage59::Flags)
bool FBarrage59GroupNativeReentry::RunTest(const FString&)
{
    FBarrageSpawnParams P;
    P.Position=FVector(100,0,0);P.Velocity=FVector(100,0,0);
    P.GravityMode=EBarrageGravityMode::None;
    P.ReleaseGravityMode=EBarrageGravityMode::None;
    P.OrbitAxis=FVector::UpVector;
    P.GroupIdentity=1234;P.GroupCenter=FVector::ZeroVector;
    P.GroupReferenceRadiusCm=100.f;P.Lifetime=5.f;
    P.MotionProgram.NumPhases=3;
    auto& Initial=P.MotionProgram.Phases[0];
    Initial.Mode=EBarrageMotionMode::FreeFlight;
    Initial.TransitionCondition=EBarrageMotionTransitionCondition::Age;
    Initial.EndAgeSeconds=.5f;
    auto& Group=P.MotionProgram.Phases[1];
    Group.bGroupOrbit=true;Group.Mode=EBarrageMotionMode::FreeFlight;
    Group.TurnRateDegrees=90.f;
    Group.GroupTravelVelocity=FVector(200,0,0);
    Group.TransitionCondition=EBarrageMotionTransitionCondition::Age;
    Group.EndAgeSeconds=1.5f;
    P.MotionProgram.Phases[2].Mode=EBarrageMotionMode::FreeFlight;
    FBarrageSimulation Sim;
    auto H=Sim.Spawn(P);
    if(!TestTrue(TEXT("Mid-stack shared orbit accepts native spawn"),H.IsSet()))return false;
    Sim.Step(.499f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Before,After;
    if(!TestTrue(TEXT("Before entry snapshot"),Sim.GetSnapshot(H,Before)))return false;
    Sim.Step(.002f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    if(!TestTrue(TEXT("After entry snapshot"),Sim.GetSnapshot(H,After)))return false;
    TestTrue(TEXT("Group entry preserves position"),(After.Position-Before.Position).Size()<1.f);
    Sim.Step(1.1f,FVector::ZeroVector,FBarrageSimulation::FGravitySampler());
    FBarrageProjectileSnapshot Released;
    if(TestTrue(TEXT("Released snapshot"),Sim.GetSnapshot(H,Released)))
    {
        TestTrue(TEXT("Group motion advances and releases"),!Released.Position.Equals(After.Position,.1));
        TestTrue(TEXT("Released flight finite"),!Released.Position.ContainsNaN()&&!Released.Velocity.ContainsNaN());
    }
    return true;
}
#endif
