#include "Misc/AutomationTest.h"
#include "BarrageIntegrationQAPresets.h"
#include "BarragePatternPreviewModel.h"
#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "BarragePlayback.h"
#include "BarrageAssets.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Barrage70
{
constexpr EAutomationTestFlags Flags=EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter;
UBarragePattern* Make(int32 Preset)
{
    auto* P=NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile=NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed=100.f;
    P->Projectile->Lifetime=7.f;
    P->Projectile->GravityMode=EBarrageGravityMode::None;
    P->Projectile->CollisionMode=EBarrageCollisionMode::Disabled;
    P->Layers=BarrageIntegrationQA::Create(Preset);
    return P;
}
int32 Shots(const FBarrageActivePlayback& Playback,int32 Layer)
{
    int32 Count=0;
    for(const auto& S:Playback.Shots) if(S.LayerIndex==Layer) ++Count;
    return Count;
}
bool Compile(UBarragePattern* P,FBarrageActivePlayback& Out)
{
    return FBarragePatternCompiler::CompilePattern(P,FTransform::Identity,false,FVector::ZeroVector,Out);
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70CollisionAim,
    "Barrage.IntegrationQA.CollisionSourceDirectionToTarget",Barrage70::Flags)
bool FBarrage70CollisionAim::RunTest(const FString&)
{
    auto* P=Barrage70::Make(4);
    TestEqual(TEXT("Point emitter with no radial ambiguity"),P->Layers[0].Settings.Formation,EBarrageFormation::Point);
    TestEqual(TEXT("Explicit uniform source direction"),P->Layers[0].Settings.Direction,EBarrageDirectionMode::Uniform);
    TestTrue(TEXT("Source points along +Y at QA proxy at (0,400,0)"),
        FMath::IsNearlyEqual(P->Layers[0].Settings.DirectionAngleDegrees,90.f));
    TestEqual(TEXT("Editable Formation Block owns same direction"),P->Layers[0].FormationBlocks[0].Geometry.Direction,EBarrageDirectionMode::Uniform);
    TestTrue(TEXT("Formation Block has +Y angle"),FMath::IsNearlyEqual(P->Layers[0].FormationBlocks[0].Geometry.DirectionAngleDegrees,90.f));
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Source compiles"),Barrage70::Compile(P,Playback)))return false;
    if(!TestEqual(TEXT("One initial projectile"),Playback.Shots.Num(),1))return false;
    TestTrue(TEXT("Compiled velocity travels toward target"),Playback.Shots[0].WorldDirection.GetSafeNormal().Equals(FVector(0,1,0),.001));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70CollisionRules,
    "Barrage.IntegrationQA.CollisionPresetsCompileAsWorldOnly",Barrage70::Flags)
bool FBarrage70CollisionRules::RunTest(const FString&)
{
    auto* P=Barrage70::Make(4);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Impact+Death compiles"),Barrage70::Compile(P,Playback)))return false;
    TestEqual(TEXT("Two World event rules"),Playback.EventLayers.Num(),2);
    FBarragePatternPreviewModel Preview;
    if(!TestTrue(TEXT("Editor preview can show source"),Preview.Rebuild(P)))return false;
    TestEqual(TEXT("Editor does not fabricate collision children"),Preview.GetCount(),1);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70DenseScheduled,
    "Barrage.IntegrationQA.DenseScheduledRelayThreeLayerCountsAndTimes",Barrage70::Flags)
bool FBarrage70DenseScheduled::RunTest(const FString&)
{
    auto* P=Barrage70::Make(5);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("896-shot relay compiles"),Barrage70::Compile(P,Playback)))return false;
    TestEqual(TEXT("128 first-wave shots"),Barrage70::Shots(Playback,0),128);
    TestEqual(TEXT("256 second-wave shots"),Barrage70::Shots(Playback,1),256);
    TestEqual(TEXT("512 third-wave shots"),Barrage70::Shots(Playback,2),512);
    TestEqual(TEXT("896 total"),Playback.Shots.Num(),896);
    for(const auto& S:Playback.Shots)
    {
        const double Expected=S.LayerIndex==0?0.:S.LayerIndex==1?.5:1.;
        TestTrue(TEXT("Dense wave launch time"),FMath::IsNearlyEqual(S.FireTime,Expected,.001));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70DenseFanout,
    "Barrage.IntegrationQA.DenseAgeFanout512AnchoredChildren",Barrage70::Flags)
bool FBarrage70DenseFanout::RunTest(const FString&)
{
    auto* P=Barrage70::Make(6);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("64 parent to 512 child fanout compiles"),Barrage70::Compile(P,Playback)))return false;
    TestEqual(TEXT("64 independent parents"),Barrage70::Shots(Playback,0),64);
    TestEqual(TEXT("512 dependent children"),Barrage70::Shots(Playback,1),512);
    TestEqual(TEXT("576 total"),Playback.Shots.Num(),576);
    for(const auto& S:Playback.Shots) if(S.LayerIndex==1)
    {
        TestTrue(TEXT("Each child has source anchor"),S.AnchorIndex!=INDEX_NONE);
        TestTrue(TEXT("Each child waits 0.5s"),FMath::IsNearlyEqual(S.FireTime,.5,.001));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70Concurrent,
    "Barrage.IntegrationQA.ConcurrentScheduledLayerIsolation",Barrage70::Flags)
bool FBarrage70Concurrent::RunTest(const FString&)
{
    auto* P=Barrage70::Make(7);
    FBarrageActivePlayback Playback;
    if(!TestTrue(TEXT("Three concurrent layers compile"),Barrage70::Compile(P,Playback)))return false;
    TestEqual(TEXT("384 shots"),Playback.Shots.Num(),384);
    for(int32 Layer=0;Layer<3;++Layer)
        TestEqual(TEXT("128 shots per independent layer"),Barrage70::Shots(Playback,Layer),128);
    for(const auto& S:Playback.Shots)
        TestTrue(TEXT("Each wave owns its schedule"),FMath::IsNearlyEqual(S.FireTime,S.LayerIndex==0?0.:S.LayerIndex==1?.25:.75,.001));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70DensePreview,
    "Barrage.IntegrationQA.DenseRelayPreviewCountAndLastWave",Barrage70::Flags)
bool FBarrage70DensePreview::RunTest(const FString&)
{
    auto* P=Barrage70::Make(5);
    FBarragePatternPreviewModel Preview;
    if(!TestTrue(TEXT("High-density preview builds"),Preview.Rebuild(P)))return false;
    TestEqual(TEXT("High-density preview preserves full emission count"),Preview.GetCount(),896);
    int32 First=0,Second=0,Third=0;
    for(const auto& Point:Preview.GetPoints())
    {
        if(Point.LayerIndex==0)++First;
        if(Point.LayerIndex==1)++Second;
        if(Point.LayerIndex==2)++Third;
    }
    TestEqual(TEXT("Preview wave A"),First,128);
    TestEqual(TEXT("Preview wave B"),Second,256);
    TestEqual(TEXT("Preview wave C"),Third,512);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70ReportVerification,
    "Barrage.IntegrationQA.ReportSeparatesPreviewFromWorldRequired",Barrage70::Flags)
bool FBarrage70ReportVerification::RunTest(const FString&)
{
    for(const int32 Index:{0,4})
    {
        auto* P=Barrage70::Make(Index);
        FBarragePatternPreviewModel Preview;
        if(!TestTrue(TEXT("Preview rebuilds"),Preview.Rebuild(P)))return false;
        const auto Result=FBarragePreviewReport::Write(P,Preview,2.0,true);
        if(!TestTrue(TEXT("Report generated"),Result.bSuccess))return false;
        if(GetDefault<UBarragePreviewReportSettings>()->bGenerateSummary)
        {
            FString Summary;
            TestTrue(TEXT("Summary loaded"),FFileHelper::LoadFileToString(Summary,*FPaths::Combine(Result.Folder,TEXT("Summary.txt"))));
            TestTrue(TEXT("Explicit policy warns preview is not a World test"),Summary.Contains(TEXT("VerificationPolicy = PREVIEW_ONLY")));
            if(Index==4)
                TestTrue(TEXT("World collision event is unverified, not counted as pass"),Summary.Contains(TEXT("verification=WORLD_REQUIRED")));
            else
                TestTrue(TEXT("Deterministic event can be inspected in preview"),Summary.Contains(TEXT("verification=PREVIEW_OBSERVED")));
        }
        IFileManager::Get().DeleteDirectory(*Result.Folder,false,true);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70PresetIdentity,
    "Barrage.IntegrationQA.DensePresetsDoNotShareLayerIds",Barrage70::Flags)
bool FBarrage70PresetIdentity::RunTest(const FString&)
{
    TSet<FGuid> Seen;
    for(int32 Index=0;Index<BarrageIntegrationQA::NumPresets;++Index)
    for(int32 Copy=0;Copy<3;++Copy)
    {
        const auto Layers=BarrageIntegrationQA::Create(Index);
        TestEqual(TEXT("Expected layer count"),Layers.Num(),(Index==6 || Index>=10)?2:3);
        for(const auto& Layer:Layers)
        {
            TestTrue(TEXT("Unique layer id on each insertion"),Layer.LayerId.IsValid()&&!Seen.Contains(Layer.LayerId));
            Seen.Add(Layer.LayerId);
        }
    }
    return true;
}
#endif
