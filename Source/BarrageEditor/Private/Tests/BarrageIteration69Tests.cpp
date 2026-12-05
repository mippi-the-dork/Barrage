#include "Misc/AutomationTest.h"
#include "BarrageAssets.h"
#include "BarragePlayback.h"
#include "BarragePatternPreviewModel.h"
#include "BarrageIntegrationQAPresets.h"
#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage69
{
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
UBarragePattern* Make(int32 Index)
{
    UBarragePattern* P = NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile = NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed = 100.f;
    P->Projectile->Lifetime = 7.f;
    P->Projectile->GravityMode = EBarrageGravityMode::None;
    P->Layers = BarrageIntegrationQA::Create(Index);
    return P;
}
bool Compile(UBarragePattern* P, FBarrageActivePlayback& Out)
{
    return FBarragePatternCompiler::CompilePattern(P, FTransform::Identity, false, FVector::ZeroVector, Out);
}
int32 LayerShots(const FBarrageActivePlayback& Out, int32 Index)
{
    int32 N=0; for (const auto& S : Out.Shots) if (S.LayerIndex==Index) ++N; return N;
}
int32 PreviewShots(const FBarragePatternPreviewModel& Preview, int32 Index)
{
    int32 N=0; for (const auto& S : Preview.GetPoints()) if (S.LayerIndex==Index) ++N; return N;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69Completion,
    "Barrage.IntegrationQA.CompletionChainProductionSchedule",Barrage69::Flags)
bool FBarrage69Completion::RunTest(const FString&)
{
    auto* P=Barrage69::Make(0);
    FBarrageActivePlayback Out;
    if (!TestTrue(TEXT("Three linked layers compile"),Barrage69::Compile(P,Out))) return false;
    TestEqual(TEXT("Source has four shots"),Barrage69::LayerShots(Out,0),4);
    TestEqual(TEXT("Completion child has two shots"),Barrage69::LayerShots(Out,1),2);
    TestEqual(TEXT("Followup has three shots"),Barrage69::LayerShots(Out,2),3);
    TestEqual(TEXT("No runtime-only event rules"),Out.EventLayers.Num(),0);
    for (const auto& S : Out.Shots)
        if (S.LayerIndex == 2) TestTrue(TEXT("Third layer must wait for completion and followup delay"),S.FireTime >= .5);
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Production preview builds"),Preview.Rebuild(P))) return false;
    TestEqual(TEXT("All nine shots in preview"),Preview.GetCount(),Out.Shots.Num());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69AgeFanout,
    "Barrage.IntegrationQA.AgeFanoutAnchoredAndIndependent",Barrage69::Flags)
bool FBarrage69AgeFanout::RunTest(const FString&)
{
    auto* P=Barrage69::Make(1);
    FBarrageActivePlayback Out;
    if (!TestTrue(TEXT("Per-parent age fanout compiles"),Barrage69::Compile(P,Out))) return false;
    TestEqual(TEXT("Three source projectiles"),Barrage69::LayerShots(Out,0),3);
    TestEqual(TEXT("Six age-spawned children"),Barrage69::LayerShots(Out,1),6);
    TestTrue(TEXT("Followup is scheduled"),Barrage69::LayerShots(Out,2)>0);
    for (const auto& S : Out.Shots)
        if (S.LayerIndex==1) TestTrue(TEXT("Age children follow their parents"),S.AnchorIndex!=INDEX_NONE);
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Age fanout preview builds"),Preview.Rebuild(P))) return false;
    TestEqual(TEXT("Age fanout preview count matches production schedule"),Preview.GetCount(),Out.Shots.Num());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69Distance,
    "Barrage.IntegrationQA.DistanceEventChainPreviewAndRuntimeRule",Barrage69::Flags)
bool FBarrage69Distance::RunTest(const FString&)
{
    auto* P=Barrage69::Make(2);
    FBarrageActivePlayback Out;
    if (!TestTrue(TEXT("Distance reaction compiles"),Barrage69::Compile(P,Out))) return false;
    TestEqual(TEXT("Only source scheduled initially"),Barrage69::LayerShots(Out,0),1);
    TestEqual(TEXT("Two chained distance rules registered"),Out.EventLayers.Num(),2);
    if (Out.EventLayers.Num()==1)
    {
        TestEqual(TEXT("Distance rule has six templates"),Out.EventLayers[0].TemplateShots.Num(),6);
        TestTrue(TEXT("Distance threshold is 150cm"),FMath::IsNearlyEqual(Out.EventLayers[0].DistanceCm,150.f));
    }
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Analytic distance preview builds"),Preview.Rebuild(P))) return false;
    TestEqual(TEXT("Preview shows six distance children"),Barrage69::PreviewShots(Preview,1),6);
    TestEqual(TEXT("Six distance children produce 12 second-hop children"),Barrage69::PreviewShots(Preview,2),12);
    for(const auto& Shot: Preview.GetPoints()) if (Shot.LayerIndex==1)
        TestTrue(TEXT("Distance children begin at 1.5s with 100cm/s profile"),FMath::IsNearlyEqual(Shot.FireTime,1.5, .03));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69Gate,
    "Barrage.IntegrationQA.ScheduledAllGateLatestPrerequisite",Barrage69::Flags)
bool FBarrage69Gate::RunTest(const FString&)
{
    auto* P=Barrage69::Make(3);
    FBarrageActivePlayback Out;
    if (!TestTrue(TEXT("Scheduled ALL gate compiles"),Barrage69::Compile(P,Out))) return false;
    TestEqual(TEXT("One immediate source"),Barrage69::LayerShots(Out,0),1);
    TestEqual(TEXT("One delayed source"),Barrage69::LayerShots(Out,1),1);
    TestEqual(TEXT("ALL gate fires only once"),Barrage69::LayerShots(Out,2),5);
    for (const auto& S: Out.Shots) if (S.LayerIndex==2)
        TestTrue(TEXT("ALL gate fires at t=1.25"),FMath::IsNearlyEqual(S.FireTime,1.25,1e-3));
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("ALL gate preview builds"),Preview.Rebuild(P))) return false;
    TestEqual(TEXT("All seven scheduled shots in preview"),Preview.GetCount(),7);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69ImpactWorldOnly,
    "Barrage.IntegrationQA.ImpactDeathRuntimeRulesWithoutFabricatedPreview",Barrage69::Flags)
bool FBarrage69ImpactWorldOnly::RunTest(const FString&)
{
    auto* P=Barrage69::Make(4);
    FBarrageActivePlayback Out;
    if (!TestTrue(TEXT("Impact+death event pattern compiles"),Barrage69::Compile(P,Out))) return false;
    TestEqual(TEXT("Only one scheduled projectile"),Out.Shots.Num(),1);
    TestEqual(TEXT("Two independent world event rules"),Out.EventLayers.Num(),2);
    if (Out.EventLayers.Num()==2)
    {
        TestEqual(TEXT("Impact template count"),Out.EventLayers[0].TemplateShots.Num(),6);
        TestEqual(TEXT("Death template count"),Out.EventLayers[1].TemplateShots.Num(),4);
    }
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Safe collision-free preview"),Preview.Rebuild(P))) return false;
    TestEqual(TEXT("World-only events not fabricated in preview"),Preview.GetCount(),1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69Identity,
    "Barrage.IntegrationQA.AllPresetsHaveIsolatedDependencyGuids",Barrage69::Flags)
bool FBarrage69Identity::RunTest(const FString&)
{
    TSet<FGuid> AllLayerIds;
    for(int32 Index=0;Index<BarrageIntegrationQA::NumPresets;++Index)
    {
        for(int32 Instance=0;Instance<2;++Instance)
        {
            TArray<FBarragePatternLayer> Layers=BarrageIntegrationQA::Create(Index);
            if(!TestEqual(TEXT("Expected generated layers"),Layers.Num(),(Index==6 || Index>=10)?2:3)) continue;
            for(const auto& L:Layers)
            {
                TestTrue(TEXT("Every layer has a fresh GUID"),L.LayerId.IsValid()&&!AllLayerIds.Contains(L.LayerId));
                AllLayerIds.Add(L.LayerId);
                for(const auto& B:L.ActivationBlocks)
                    if(B.Kind==EBarrageActivationBlockKind::Trigger&&B.Trigger!=EBarrageLayerActivation::PatternStart)
                    {
                        bool bFound=false;
                        for(const auto& Source:Layers) bFound |= Source.LayerId==B.SourceLayerId;
                        TestTrue(TEXT("Dependency belongs to this generated scenario"),bFound);
                    }
            }
        }
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69ScheduledOrdering,
    "Barrage.IntegrationQA.CompletionChainSourceTimingAndNoDuplicates",Barrage69::Flags)
bool FBarrage69ScheduledOrdering::RunTest(const FString&)
{
    auto* P=Barrage69::Make(0);
    FBarrageActivePlayback Out;
    if (!TestTrue(TEXT("Completion schedule compiles"),Barrage69::Compile(P,Out))) return false;
    TArray<double> A;
    double BTime=-1,Ctime=-1;
    for(const auto& Shot:Out.Shots)
    {
        if(Shot.LayerIndex==0) A.Add(Shot.FireTime);
        if(Shot.LayerIndex==1) BTime=Shot.FireTime;
        if(Shot.LayerIndex==2) Ctime=Shot.FireTime;
    }
    A.Sort();
    if (!TestEqual(TEXT("Four staggered parent times"),A.Num(),4)) return false;
    for(int32 I=0;I<4;++I)
        TestTrue(TEXT("Staggered source emits at 0,0.1,0.2,0.3"),FMath::IsNearlyEqual(A[I],.1*I,.001));
    TestTrue(TEXT("Child begins 0.25s after last source emission"),FMath::IsNearlyEqual(BTime,.55,.002));
    TestTrue(TEXT("Third layer starts 0.2s after child"),FMath::IsNearlyEqual(Ctime,.75,.002));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69ReportEvidence,
    "Barrage.IntegrationQA.ReportPerLayerEvidenceAndWorldOnlyPolicy",Barrage69::Flags)
bool FBarrage69ReportEvidence::RunTest(const FString&)
{
    for(int32 Index : {0,4})
    {
        auto* P=Barrage69::Make(Index);
        FBarragePatternPreviewModel Preview;
        if (!TestTrue(TEXT("QA scenario preview rebuilds"),Preview.Rebuild(P))) return false;
        const auto Result=FBarragePreviewReport::Write(P,Preview,2.0,true);
        if (!TestTrue(TEXT("Report generated"),Result.bSuccess)) return false;
        if(GetDefault<UBarragePreviewReportSettings>()->bGenerateSummary)
        {
            FString Summary;
            const bool bLoaded=FFileHelper::LoadFileToString(Summary,*FPaths::Combine(Result.Folder,TEXT("Summary.txt")));
            TestTrue(TEXT("Summary available"),bLoaded);
            TestTrue(TEXT("Evidence section exists"),Summary.Contains(TEXT("--- Per-Layer Event Evidence ---")));
            for(int32 L=0;L<3;++L)
                TestTrue(TEXT("Every layer has evidence"),Summary.Contains(FString::Printf(TEXT("LayerEvidence[%d]"),L)));
            if(Index==4)
                TestTrue(TEXT("World-only dependent activation is flagged"),Summary.Contains(TEXT("world_event_dependent=true")));
        }
        IFileManager::Get().DeleteDirectory(*Result.Folder,false,true);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69Repeatability,
    "Barrage.IntegrationQA.DistanceChainRandomAccessIsDeterministic",Barrage69::Flags)
bool FBarrage69Repeatability::RunTest(const FString&)
{
    auto* P=Barrage69::Make(2);
    FBarragePatternPreviewModel Preview;
    if (!TestTrue(TEXT("Distance event-chain preview rebuilds"),Preview.Rebuild(P))) return false;
    const auto& Points=Preview.GetPoints();
    if (!TestTrue(TEXT("Second-hop children exist"),Points.Num()>9)) return false;
    const double T[]={.5,1.5,2.,3.};
    for(int32 I=0;I<Points.Num();++I)
        for(const double Time:T)
        {
            const FVector Expected=Preview.EvaluatePosition(I,Time);
            Preview.EvaluatePosition(I,6.);
            TestTrue(TEXT("Random-access event-child position stable"),Expected.Equals(Preview.EvaluatePosition(I,Time),.0001));
        }
    return true;
}

#endif
