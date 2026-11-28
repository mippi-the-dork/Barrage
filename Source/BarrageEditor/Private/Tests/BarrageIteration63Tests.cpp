#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarragePatternPreviewModel.h"
#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage63
{
constexpr EAutomationTestFlags Flags=EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter;
FBarrageMotionBlock Move(EBarrageMovementMode Mode)
{
    FBarrageMotionBlock B; B.BlockId=FGuid::NewGuid(); B.Kind=EBarrageMotionBlockKind::Movement;
    B.Movement=Mode; B.TurnRateDegrees=90.f;
    if(Mode==EBarrageMovementMode::GroupOrbit) B.GroupTravelVelocity=FVector(100,0,0);
    return B;
}
FBarrageMotionBlock Transition(EBarrageMotionTransitionCondition Condition, float Value)
{
    FBarrageMotionBlock B; B.BlockId=FGuid::NewGuid(); B.Kind=EBarrageMotionBlockKind::Transition;
    B.TransitionCondition=Condition;
    if(Condition==EBarrageMotionTransitionCondition::Distance) B.TransitionDistanceCm=Value;
    else if(Condition==EBarrageMotionTransitionCondition::Age) B.TransitionAgeSeconds=Value;
    B.ExitSpeedPolicy=EBarrageTransitionSpeedPolicy::ProfileSpeed;
    return B;
}
UBarragePattern* NewPattern()
{
    UBarragePattern* P=NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile=NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed=100.f;
    P->Projectile->Lifetime=5.f;
    P->InitializeNewPattern();
    P->Layers[0].Settings.Count=1;
    P->Layers[0].FormationBlocks[0].Geometry.Count=1;
    return P;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage63FixedSpeedUnits,
    "Barrage.Editor.Reporting.FixedCustomSpeedUnits",Barrage63::Flags)
bool FBarrage63FixedSpeedUnits::RunTest(const FString&)
{
    const FProperty* Property=FBarrageMotionBlock::StaticStruct()->FindPropertyByName(
        GET_MEMBER_NAME_CHECKED(FBarrageMotionBlock,ExitCustomSpeedCmPerSecond));
    if(!TestNotNull(TEXT("Custom speed property"),Property)) return false;
    TestEqual(TEXT("Serialized unit stays cm/s"),Property->GetMetaData(TEXT("Units")),FString(TEXT("cm/s")));
    FBarrageMotionBlock B;
    B.ExitSpeedPolicy=EBarrageTransitionSpeedPolicy::CustomSpeed;
    B.ExitCustomSpeedCmPerSecond=250.f;
    TestEqual(TEXT("Entering 250 means exactly 250 cm/s"),B.ExitCustomSpeedCmPerSecond,250.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage63DistancePreviewEvents,
    "Barrage.Editor.Reporting.DistanceBoundaryFromPreviewEvaluator",Barrage63::Flags)
bool FBarrage63DistancePreviewEvents::RunTest(const FString&)
{
    using namespace Barrage63;
    UBarragePattern* P=NewPattern();
    FBarragePatternLayer& L=P->Layers[0];
    L.Settings.Formation=EBarrageFormation::Ring;
    L.Settings.Count=8;
    L.Settings.Radius=100.f;
    L.FormationBlocks[0].Geometry=L.Settings;
    L.MotionBlocks={Move(EBarrageMovementMode::Orbit),
        Transition(EBarrageMotionTransitionCondition::Distance,100.f*PI*.5f),
        Move(EBarrageMovementMode::Profile)};
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Orbit preview builds"),Model.Rebuild(P))) return false;
    if(!TestTrue(TEXT("Eight shots created"),Model.GetCount()==8)) return false;
    for(int32 I=0;I<Model.GetCount();++I)
    {
        const TArray<FBarragePreviewMotionEvent> Events=Model.EvaluateMotionEvents(I,2.0);
        if(!TestEqual(TEXT("Exactly one orbit Distance exit"),Events.Num(),1)) continue;
        TestEqual(TEXT("Condition is Distance"),int32(Events[0].Condition),int32(EBarrageMotionTransitionCondition::Distance));
        TestEqual(TEXT("Exited phase zero"),Events[0].FromPhase,0);
        TestTrue(TEXT("Release near one second"),FMath::IsNearlyEqual(Events[0].Time,1.0,0.002));
    }
    const FBarragePreviewReportResult Report=FBarragePreviewReport::Write(P,Model,2.0,true);
    if(!TestTrue(*Report.Message,Report.bSuccess)) return false;
    FString Csv;
    TestTrue(TEXT("CSV loads"),FFileHelper::LoadFileToString(Csv,*FPaths::Combine(Report.Folder,TEXT("ProjectileTimeline.csv"))));
    TestTrue(TEXT("CSV contains Distance events"),Csv.Contains(TEXT(",distance_transition,")));
    IFileManager::Get().DeleteDirectory(*Report.Folder,false,true);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage63NextEmissionPreviewEvents,
    "Barrage.Editor.Reporting.NextEmissionBoundaryFromPreviewEvaluator",Barrage63::Flags)
bool FBarrage63NextEmissionPreviewEvents::RunTest(const FString&)
{
    using namespace Barrage63;
    UBarragePattern* P=NewPattern();
    FBarragePatternLayer& L=P->Layers[0];
    L.MotionBlocks={Move(EBarrageMovementMode::Stationary),
        Transition(EBarrageMotionTransitionCondition::NextEmission,0.f),
        Move(EBarrageMovementMode::Profile)};
    FBarrageEmissionBlock Repeat;
    Repeat.BlockId=FGuid::NewGuid();
    Repeat.Kind=EBarrageEmissionBlockKind::Repeat;
    Repeat.RepeatCount=3;
    Repeat.IntervalSeconds=.25f;
    L.EmissionBlocks.Add(Repeat);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("NextEmission preview builds"),Model.Rebuild(P))) return false;
    if(!TestEqual(TEXT("Three shots created"),Model.GetCount(),3)) return false;
    int32 TransitionCount=0;
    for(int32 I=0;I<Model.GetCount();++I)
    {
        const TArray<FBarragePreviewMotionEvent> Events=Model.EvaluateMotionEvents(I,1.5);
        TransitionCount+=Events.Num();
        for(const FBarragePreviewMotionEvent& Event:Events)
            TestEqual(TEXT("NextEmission transition condition preserved"),int32(Event.Condition),
                int32(EBarrageMotionTransitionCondition::NextEmission));
    }
    TestEqual(TEXT("Only first two shots have a later distinct emission"),TransitionCount,2);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage63GroupDistancePreviewEvents,
    "Barrage.Editor.Reporting.GroupOrbitDistanceBoundaryFromPreviewEvaluator",Barrage63::Flags)
bool FBarrage63GroupDistancePreviewEvents::RunTest(const FString&)
{
    using namespace Barrage63;
    UBarragePattern* P=NewPattern();
    FBarragePatternLayer& L=P->Layers[0];
    L.Settings.Formation=EBarrageFormation::Ring;
    L.Settings.Count=8;
    L.Settings.Radius=100.f;
    L.FormationBlocks[0].Geometry=L.Settings;
    L.MotionBlocks={Move(EBarrageMovementMode::GroupOrbit),
        Transition(EBarrageMotionTransitionCondition::Distance,100.f*PI*.5f),
        Move(EBarrageMovementMode::Profile)};
    FBarrageEmissionBlock Stagger;
    Stagger.BlockId=FGuid::NewGuid();
    Stagger.Kind=EBarrageEmissionBlockKind::Stagger;
    Stagger.IntervalSeconds=.0625f;
    L.EmissionBlocks.Add(Stagger);
    FBarragePatternPreviewModel Model;
    if(!TestTrue(TEXT("Group Orbit Distance preview builds"),Model.Rebuild(P))) return false;
    if(!TestEqual(TEXT("Eight staggered shots"),Model.GetCount(),8)) return false;
    int32 Count=0;
    for(int32 I=0;I<Model.GetCount();++I)
    {
        const auto Events=Model.EvaluateMotionEvents(I,2.5);
        Count+=Events.Num();
        for(const auto& Event:Events)
            TestEqual(TEXT("Group Orbit event is a Distance exit"),int32(Event.Condition),
                int32(EBarrageMotionTransitionCondition::Distance));
    }
    TestEqual(TEXT("Every Group Orbit member has an exact release event"),Count,8);
    return true;
}

#endif
