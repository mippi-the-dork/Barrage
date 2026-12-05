#include "BarrageTestPatternUtils.h"
#include "BarrageIntegrationQAPresets.h"
#include "Misc/AutomationTest.h"
#include "BarrageWorldTestTarget.h"
#include "BarrageEmitter.h"
#include "BarrageEmitterComponent.h"
#include "BarrageWorldSubsystem.h"
#include "BarrageAssets.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/WorldInitializationValues.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace BarrageWorldTests
{
    constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
    // This is an independent Game World, not the editor's current level. These tests
    // must not modify user maps, PIE state, or need a manually placed asset.
    class FWorldFixture
    {
    public:
        UWorld* World = nullptr;
        FWorldFixture()
        {
            if (!GEngine) return;
            // UE 5.8 CreateWorld initializes the World (including its WorldSettings)
            // unless bInSkipInitWorld is requested. Calling InitializeNewWorld again
            // creates a second WorldSettings and can fatally crash the Editor.
            const UWorld::InitializationValues InitValues = UWorld::InitializationValues()
                .AllowAudioPlayback(false)
                .CreatePhysicsScene(true)
                .CreateNavigation(false)
                .CreateAISystem(false)
                .RequiresHitProxies(false);
            World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None,
                nullptr, true, ERHIFeatureLevel::Num, &InitValues);
            if (!World) return;
            FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
            Context.SetCurrentWorld(World);
        }
        ~FWorldFixture()
        {
            if (World)
            {
                if (GEngine) GEngine->DestroyWorldContext(World);
                World->DestroyWorld(false);
                World = nullptr;
            }
        }
        UBarrageWorldSubsystem* GetBarrage() const
        {
            return World ? World->GetSubsystem<UBarrageWorldSubsystem>() : nullptr;
        }
    };

    UBarrageProjectileProfile* Profile()
    {
        UBarrageProjectileProfile* Result = NewObject<UBarrageProjectileProfile>(GetTransientPackage());
        Result->Speed = 1200.0f;
        Result->Lifetime = 3.0f;
        Result->GravityMode = EBarrageGravityMode::None;
        return Result;
    }
}

// Regression for the UE 5.8 CreateWorld / InitializeNewWorld double-init crash.
// A new World should already be initialized and own exactly one WorldSettings.
// Repeat across fixtures to catch leftover World lifecycle/name conflicts.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldFixtureInitialization,
    "Barrage.World.Fixture.WorldSettingsSingleInitialization", BarrageWorldTests::Flags)
bool FBarrageWorldFixtureInitialization::RunTest(const FString&)
{
    for (int32 Attempt = 0; Attempt < 3; ++Attempt)
    {
        BarrageWorldTests::FWorldFixture Fixture;
        if (!TestNotNull(TEXT("Transient game World created"), Fixture.World)) return false;
        TestTrue(TEXT("CreateWorld initialized the World"), Fixture.World->IsInitialized());
        AWorldSettings* Settings = Fixture.World->GetWorldSettings();
        if (!TestNotNull(TEXT("WorldSettings available without a second InitializeNewWorld"), Settings))
            return false;

        int32 SettingsActorCount = 0;
        for (TActorIterator<AWorldSettings> It(Fixture.World); It; ++It)
            ++SettingsActorCount;
        TestEqual(TEXT("Exactly one WorldSettings actor"), SettingsActorCount, 1);
        if (!TestNotNull(TEXT("Barrage subsystem exists in the transient World"), Fixture.GetBarrage()))
            return false;
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldMesh, "Barrage.World.Renderer.InstancedMeshFrame", BarrageWorldTests::Flags)
bool FBarrageWorldMesh::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage = Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World subsystem"), Barrage)) return false;
    UBarrageProjectileProfile* Profile = BarrageWorldTests::Profile();
    UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (!TestNotNull(TEXT("Engine sphere asset"), Sphere)) return false;
    Profile->Mesh = Sphere;
    TestTrue(TEXT("Spawned"), Barrage->SpawnProfile(Profile, FVector::ZeroVector, FVector::ForwardVector).IsSet());
    Barrage->Tick(1.0f / 60.0f);
    const FBarrageFrameStats Stats = Barrage->GetFrameStats();
    TestEqual(TEXT("One projectile live"), Stats.ActiveProjectiles, 1);
    TestEqual(TEXT("One mesh instance"), Stats.RenderedInstances, 1);
    TestEqual(TEXT("One mesh batch"), Stats.RenderBatches, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldStationaryBatch,
    "Barrage.World.Renderer.UnchangedBatchSkipsUpload", BarrageWorldTests::Flags)
bool FBarrageWorldStationaryBatch::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage = Fixture.GetBarrage();
    if (!TestNotNull(TEXT("Subsystem"), Barrage)) return false;
    UBarrageProjectileProfile* Profile = BarrageWorldTests::Profile();
    Profile->Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    Profile->Speed = 0.0f;
    if (!TestNotNull(TEXT("Sphere"), Profile->Mesh.Get())) return false;
    TestTrue(TEXT("Spawn stationary profile"), Barrage->SpawnProfile(Profile, FVector::ZeroVector, FVector::ForwardVector).IsSet());
    Barrage->Tick(1.0f / 60.0f);
    const FBarrageFrameStats Initial = Barrage->GetFrameStats();
    TestEqual(TEXT("Initial render batch rebuilt once"), Initial.RebuiltRenderBatches, 1);
    Barrage->Tick(1.0f / 60.0f);
    const FBarrageFrameStats Second = Barrage->GetFrameStats();
    TestEqual(TEXT("Stationary batch avoids upload"), Second.SkippedRenderBatches, 1);
    TestEqual(TEXT("Stationary batch no upload"), Second.UploadedRenderBatches, 0);
    TestEqual(TEXT("Stationary batch no rebuild"), Second.RebuiltRenderBatches, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldMovingBatch,
    "Barrage.World.Renderer.MovingBatchStillUploads", BarrageWorldTests::Flags)
bool FBarrageWorldMovingBatch::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage = Fixture.GetBarrage();
    if (!TestNotNull(TEXT("Subsystem"), Barrage)) return false;
    UBarrageProjectileProfile* Profile = BarrageWorldTests::Profile();
    Profile->Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    Profile->Speed = 400.0f;
    if (!TestNotNull(TEXT("Sphere"), Profile->Mesh.Get())) return false;
    TestTrue(TEXT("Spawn moving profile"), Barrage->SpawnProfile(Profile, FVector::ZeroVector, FVector::ForwardVector).IsSet());
    Barrage->Tick(1.0f / 60.0f);
    Barrage->Tick(1.0f / 60.0f);
    const FBarrageFrameStats Stats = Barrage->GetFrameStats();
    TestEqual(TEXT("Moving transform uploaded"), Stats.UploadedRenderBatches, 1);
    TestEqual(TEXT("Moving batch not skipped"), Stats.SkippedRenderBatches, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldImpactDamage, "Barrage.World.Collision.PointDamageDelivered", BarrageWorldTests::Flags)
bool FBarrageWorldImpactDamage::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage = Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World subsystem"), Barrage)) return false;
    ABarrageWorldTestTarget* Target = Fixture.World->SpawnActor<ABarrageWorldTestTarget>(
        FVector::ZeroVector, FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Damage target"), Target)) return false;
    UBarrageProjectileProfile* Profile = BarrageWorldTests::Profile();
    Profile->CollisionMode = EBarrageCollisionMode::Destroy;
    Profile->CollisionRadius = 5.0f;
    Profile->PayloadMode = EBarragePayloadMode::PointDamage;
    Profile->PointDamage = 25.0f;
    TestTrue(TEXT("Projectile accepted"), Barrage->SpawnProfile(Profile, FVector(-180, 0, 0), FVector::ForwardVector).IsSet());
    int32 Hits = 0;
    for (int32 Step = 0; Step < 30; ++Step)
    {
        Barrage->Tick(1.0f / 60.0f);
        Hits += Barrage->GetFrameStats().CollisionHits;
    }
    TestTrue(TEXT("Physics world reported a collision"), Hits >= 1);
    TestEqual(TEXT("One damage delivery"), Target->ReceivedDamageEvents, 1);
    TestTrue(TEXT("Exact damage amount"), FMath::IsNearlyEqual(Target->ReceivedDamage, 25.0f, 0.001f));
    TestEqual(TEXT("Destroyed on impact"), Barrage->GetProjectileCount(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldPlaybackIsolation, "Barrage.World.Emitter.IndependentSchedules", BarrageWorldTests::Flags)
bool FBarrageWorldPlaybackIsolation::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage = Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World subsystem"), Barrage)) return false;
    UBarrageProjectileProfile* Profile = BarrageWorldTests::Profile();
    UBarragePattern* Pattern = NewObject<UBarragePattern>(GetTransientPackage());
    Pattern->Projectile = Profile;
    Pattern->InitializeNewPattern();
    Pattern->Layers[0].Settings.Preset = EBarragePatternPreset::Burst;
    Pattern->Layers[0].Settings.bComposable = false;
    Pattern->Layers[0].Settings.Count = 40;
    Pattern->Layers[0].Settings.IntervalSeconds = 0.1f;
    ABarrageEmitter* First = Fixture.World->SpawnActor<ABarrageEmitter>(FVector(-500, 0, 0), FRotator::ZeroRotator);
    ABarrageEmitter* Second = Fixture.World->SpawnActor<ABarrageEmitter>(FVector(500, 0, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("First emitter"), First) || !TestNotNull(TEXT("Second emitter"), Second)) return false;
    First->Emitter->Content = EBarrageEmitterContent::Pattern;
    BarrageTestPattern::Prepare(Pattern);
    First->Emitter->Pattern = Pattern;
    Second->Emitter->Content = EBarrageEmitterContent::Pattern;
    Second->Emitter->Pattern = Pattern;
    TestTrue(TEXT("First started"), First->Emitter->Play());
    TestTrue(TEXT("Second started"), Second->Emitter->Play());
    TestEqual(TEXT("Two active schedules"), Barrage->GetActivePatternCount(), 2);
    Barrage->Tick(1.0f / 60.0f);
    const int32 ShotsBeforeStop = Barrage->GetProjectileCount();
    TestEqual(TEXT("Only first cancels"), First->Emitter->Stop(), 1);
    TestEqual(TEXT("One schedule remains"), Barrage->GetActivePatternCount(), 1);
    for (int32 Step = 0; Step < 20; ++Step) Barrage->Tick(1.0f / 60.0f);
    TestTrue(TEXT("Other emitter continued"), Barrage->GetProjectileCount() > ShotsBeforeStop);
    TestEqual(TEXT("Second cancels"), Second->Emitter->Stop(), 1);
    return true;
}

namespace BarrageEventTests
{
    UBarragePattern* Make(const EBarrageLayerActivation Activation, float Speed, float Lifetime,
        int32 ChildCount, float DistanceCm=20.0f)
    {
        UBarragePattern* Pattern=NewObject<UBarragePattern>(GetTransientPackage());
        Pattern->Projectile=NewObject<UBarrageProjectileProfile>(Pattern);
        Pattern->Projectile->Speed=Speed;
        Pattern->Projectile->Lifetime=Lifetime;
        Pattern->Projectile->GravityMode=EBarrageGravityMode::None;
        Pattern->InitializeNewPattern();
        Pattern->Layers.Reset();
        FBarragePatternLayer Source;
        Source.Name=TEXT("Source");Source.LayerId=FGuid::NewGuid();
        Source.Settings=FBarragePatternLibrary::MakeComposable(FBarragePatternSettings());
        Source.Settings.Formation=EBarrageFormation::Point;
        Source.Settings.Direction=EBarrageDirectionMode::Uniform;
        Source.Settings.Count=1;
        FBarragePatternLayer Child;
        Child.Name=TEXT("Triggered Child");Child.LayerId=FGuid::NewGuid();
        Child.Settings=FBarragePatternLibrary::MakeComposable(FBarragePatternSettings());
        Child.Settings.Formation=EBarrageFormation::Ring;
        Child.Settings.Count=ChildCount;
        Child.Settings.Radius=0.0f;
        Child.Activation=Activation;
        Child.SourceLayerId=Source.LayerId;
        Child.TriggerDistanceCm=DistanceCm;
        Pattern->Layers.Add(Source);
        Pattern->Layers.Add(Child);
        BarrageTestPattern::Prepare(Pattern);
        return Pattern;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldEventDistance,
    "Barrage.World.Events.DistanceActivatedOnce", BarrageWorldTests::Flags)
bool FBarrageWorldEventDistance::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World Barrage subsystem"),Barrage))return false;
    UBarragePattern* Pattern=BarrageEventTests::Make(EBarrageLayerActivation::AfterProjectileDistance,120.0f,3.0f,3,10.0f);
    const auto Handle=Barrage->StartPatternTracked(Pattern,FTransform::Identity,false,FVector::ZeroVector);
    if(!TestTrue(TEXT("Event-driven playback starts"),Handle.IsSet()))return false;
    TestEqual(TEXT("Only source initially alive"),Barrage->GetProjectileCount(),1);
    TestTrue(TEXT("Playback remains active for event"),Barrage->IsPlaybackActive(Handle));
    for(int32 I=0;I<12;++I)Barrage->Tick(1.0f/60.0f);
    TestEqual(TEXT("Exactly 3 child shots plus parent"),Barrage->GetProjectileCount(),4);
    for(int32 I=0;I<12;++I)Barrage->Tick(1.0f/60.0f);
    TestEqual(TEXT("Distance trigger activates once per source"),Barrage->GetProjectileCount(),4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldEveryNthDistance,
    "Barrage.World.Events.EveryNthRuntimeCondition", BarrageWorldTests::Flags)
bool FBarrageWorldEveryNthDistance::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Barrage world"),Barrage))return false;
    UBarragePattern* Pattern=BarrageEventTests::Make(EBarrageLayerActivation::AfterProjectileDistance,120.f,3.f,1,10.f);
    Pattern->Layers[0].Settings.Count=4;
    Pattern->Layers[0].FormationBlocks[0].Geometry.Formation=EBarrageFormation::Ring;
    Pattern->Layers[0].FormationBlocks[0].Geometry.Radius=20.f;
    FBarrageActivationBlock Condition;
    Condition.BlockId=FGuid::NewGuid();Condition.Kind=EBarrageActivationBlockKind::Filter;Condition.EveryNth=2;
    Pattern->Layers[1].ActivationBlocks.Add(Condition);
    const FBarragePlaybackHandle Handle=Barrage->StartPatternTracked(Pattern,FTransform::Identity,false,FVector::ZeroVector);
    if(!TestTrue(TEXT("Event-conditioned playback"),Handle.IsSet()))return false;
    TestEqual(TEXT("Four source shots"),Barrage->GetProjectileCount(),4);
    for(int32 I=0;I<14;++I)Barrage->Tick(1.f/60.f);
    TestEqual(TEXT("Only two child activations survive Every Nth"),Barrage->GetProjectileCount(),6);
    for(int32 I=0;I<10;++I)Barrage->Tick(1.f/60.f);
    TestEqual(TEXT("No duplicate event firing"),Barrage->GetProjectileCount(),6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldEventExpiration,
    "Barrage.World.Events.ExpirationCapturesLastPosition", BarrageWorldTests::Flags)
bool FBarrageWorldEventExpiration::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World Barrage subsystem"),Barrage))return false;
    UBarragePattern* Pattern=BarrageEventTests::Make(EBarrageLayerActivation::OnProjectileExpired,60.0f,0.10f,2);
    const auto Handle=Barrage->StartPatternTracked(Pattern,FTransform::Identity,false,FVector::ZeroVector);
    if(!TestTrue(TEXT("Tracked playback exists while source is alive"),Handle.IsSet()))return false;
    for(int32 I=0;I<8;++I)Barrage->Tick(1.0f/60.0f);
    TestEqual(TEXT("Parent expired, two children spawned at final position"),Barrage->GetProjectileCount(),2);
    return true;
}

// Real UWorld collision is required here. A collision-destroying source should
// independently activate both Impact and Destroyed dependents exactly once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldEventImpactAndDeath,
    "Barrage.World.Events.CollisionImpactAndDeath", BarrageWorldTests::Flags)
bool FBarrageWorldEventImpactAndDeath::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage=Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World Barrage subsystem"),Barrage)) return false;
    ABarrageWorldTestTarget* Target=Fixture.World->SpawnActor<ABarrageWorldTestTarget>(
        FVector::ZeroVector,FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Blocking collision target"),Target)) return false;

    UBarragePattern* Pattern=BarrageEventTests::Make(
        EBarrageLayerActivation::OnProjectileImpact,1200.0f,2.0f,2);
    Pattern->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    Pattern->Projectile->CollisionRadius=5.0f;
    Pattern->Projectile->CollisionChannel=ECC_Visibility;
    UBarrageProjectileProfile* ChildProfile=NewObject<UBarrageProjectileProfile>(Pattern);
    ChildProfile->Speed=0.0f;
    ChildProfile->Lifetime=2.0f;
    ChildProfile->GravityMode=EBarrageGravityMode::None;
    ChildProfile->CollisionMode=EBarrageCollisionMode::Disabled;
    Pattern->Layers[1].Projectile=ChildProfile;

    FBarragePatternLayer Destroyed=Pattern->Layers[1];
    Destroyed.LayerId=FGuid::NewGuid();
    Destroyed.Name=TEXT("Collision Destruction Burst");
    Destroyed.Activation=EBarrageLayerActivation::OnProjectileDeath;
    Destroyed.Settings.Count=3;
    Pattern->Layers.Add(Destroyed);

    const FBarragePlaybackHandle Handle=Barrage->StartPatternTracked(Pattern,
        FTransform(FVector(-180,0,0)),false,FVector::ZeroVector);
    if (!TestTrue(TEXT("Event playback started"),Handle.IsSet())) return false;
    TestEqual(TEXT("Only source initially exists"),Barrage->GetProjectileCount(),1);
    int32 CollisionHits=0;
    for(int32 I=0;I<20;++I)
    {
        Barrage->Tick(1.0f/60.0f);
        CollisionHits+=Barrage->GetFrameStats().CollisionHits;
    }
    TestTrue(TEXT("World collision actually occurred"),CollisionHits>=1);
    TestEqual(TEXT("Two impact children plus three death children, parent removed"),
        Barrage->GetProjectileCount(),5);
    for(int32 I=0;I<5;++I) Barrage->Tick(1.0f/60.0f);
    TestEqual(TEXT("Both collision events fire only once"),Barrage->GetProjectileCount(),5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrageWorldEventChainPerformance,
    "Barrage.Performance.WorldEventChainThousand", BarrageWorldTests::Flags)
bool FBarrageWorldEventChainPerformance::RunTest(const FString&)
{
    // A transient real World exercises the event watcher/pending queue path,
    // which the old CPU-only benchmark never measured. No arbitrary FPS threshold.
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Barrage = Fixture.GetBarrage();
    if (!TestNotNull(TEXT("Game World Barrage subsystem"), Barrage)) return false;
    UBarrageProjectileProfile* SourceProfile = BarrageWorldTests::Profile();
    SourceProfile->Speed = 100.0f;
    SourceProfile->Lifetime = 0.4f;
    SourceProfile->CollisionMode = EBarrageCollisionMode::Disabled;
    UBarrageProjectileProfile* BurstProfile = BarrageWorldTests::Profile();
    BurstProfile->Speed = 150.0f;
    BurstProfile->Lifetime = 5.0f;
    BurstProfile->CollisionMode = EBarrageCollisionMode::Disabled;
    // Give the child a normal mesh, so batch uploads are part of this benchmark.
    BurstProfile->Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (!TestNotNull(TEXT("Benchmark mesh"), BurstProfile->Mesh.Get())) return false;
    UBarragePattern* Pattern = NewObject<UBarragePattern>(GetTransientPackage());
    Pattern->Projectile = SourceProfile;
    Pattern->InitializeNewPattern();
    Pattern->Layers.Reset();
    FBarragePatternLayer Parent;
    Parent.Name = TEXT("Sources");
    Parent.LayerId = FGuid::NewGuid();
    Parent.Settings.bComposable = true;
    Parent.Settings.Formation = EBarrageFormation::Point;
    Parent.Settings.Direction = EBarrageDirectionMode::Uniform;
    Parent.Settings.Count = 50;
    Parent.Settings.Emission = EBarrageEmissionMode::Instant;
    Parent.Settings.Modifier = EBarrageFormationModifier::None;
    Pattern->Layers.Add(Parent);
    FBarragePatternLayer Burst;
    Burst.Name = TEXT("Death Burst");
    Burst.LayerId = FGuid::NewGuid();
    Burst.Activation = EBarrageLayerActivation::OnProjectileExpired;
    Burst.SourceLayerId = Parent.LayerId;
    Burst.Projectile = BurstProfile;
    Burst.Settings.bComposable = true;
    Burst.Settings.Formation = EBarrageFormation::Ring;
    Burst.Settings.Direction = EBarrageDirectionMode::RadialOutward;
    Burst.Settings.Modifier = EBarrageFormationModifier::None;
    Burst.Settings.Emission = EBarrageEmissionMode::Instant;
    Burst.Settings.Count = 20;
    Pattern->Layers.Add(Burst);
    if (!TestTrue(TEXT("Benchmark Block stack ready"),BarrageTestPattern::Prepare(Pattern))) return false;
    if (!TestEqual(TEXT("50 source shots accepted"),Barrage->PlayPattern(Pattern,FTransform::Identity,false,FVector::ZeroVector),50)) return false;
    int32 PeakLive=0,PeakWatched=0,PeakPending=0;
    double TotalCpuMs=0,SimulationCpuMs=0,EventCpuMs=0,PlaybackCpuMs=0,MeshCpuMs=0;
    const double Start=FPlatformTime::Seconds();
    for (int32 Step=0;Step<90;++Step)
    {
        Barrage->Tick(1.0f/60.0f);
        const FBarrageFrameStats Stats=Barrage->GetFrameStats();
        PeakLive=FMath::Max(PeakLive,Stats.ActiveProjectiles);
        PeakWatched=FMath::Max(PeakWatched,Stats.ObservedProjectiles);
        PeakPending=FMath::Max(PeakPending,Stats.PendingEventShots);
        TotalCpuMs+=Stats.FrameMilliseconds;
        SimulationCpuMs+=Stats.SimulationMilliseconds;
        EventCpuMs+=Stats.EventProcessingMilliseconds;
        PlaybackCpuMs+=Stats.PlaybackMilliseconds;
        MeshCpuMs+=Stats.RenderingMilliseconds;
    }
    const double WallMs=(FPlatformTime::Seconds()-Start)*1000.0;
    AddInfo(FString::Printf(TEXT("World event-chain 50->1000 shots over 90 ticks: CPU=%.3fms (simulation=%.3f, events=%.3f, playback=%.3f, mesh=%.3f); wall=%.3fms; peaks: live=%d watched=%d pending=%d. No hard performance threshold; includes ISM CPU but not GPU time."),
        TotalCpuMs,SimulationCpuMs,EventCpuMs,PlaybackCpuMs,MeshCpuMs,WallMs,PeakLive,PeakWatched,PeakPending));
    TestEqual(TEXT("Exactly 1000 child projectiles remain"),Barrage->GetProjectileCount(),1000);
    TestTrue(TEXT("Observed source projectiles before expiration"),PeakWatched>=50);
    TestTrue(TEXT("Chain reached 1000 simultaneous projectiles"),PeakLive>=1000);
    return true;
}


// Iteration 69: exercise the same editable QA recipes through the actual World
// subsystem. These tests do not use the editor's approximation of world events.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69WorldDistanceChain,
    "Barrage.World.IntegrationQA.TwoHopDistanceChainRealWorld", BarrageWorldTests::Flags)
bool FBarrage69WorldDistanceChain::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Subsystem=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Game World subsystem"),Subsystem)) return false;
    UBarragePattern* P=NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile=NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed=100.f;
    P->Projectile->Lifetime=7.f;
    P->Projectile->GravityMode=EBarrageGravityMode::None;
    P->Projectile->CollisionMode=EBarrageCollisionMode::Disabled;
    P->Layers=BarrageIntegrationQA::Create(2);
    const auto Handle=Subsystem->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector);
    if(!TestTrue(TEXT("Two-hop distance playback starts"),Handle.IsSet())) return false;
    TestEqual(TEXT("Only the root exists at launch"),Subsystem->GetProjectileCount(),1);
    for(int32 I=0;I<180;++I) Subsystem->Tick(1.f/60.f);
    TestEqual(TEXT("Root plus six first-hop plus twelve second-hop live"),Subsystem->GetProjectileCount(),19);
    for(int32 I=0;I<30;++I) Subsystem->Tick(1.f/60.f);
    TestEqual(TEXT("Two-hop triggers do not repeat"),Subsystem->GetProjectileCount(),19);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage69WorldAllGate,
    "Barrage.World.IntegrationQA.ScheduledAllGateActualPlayback", BarrageWorldTests::Flags)
bool FBarrage69WorldAllGate::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    UBarrageWorldSubsystem* Subsystem=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Game World subsystem"),Subsystem)) return false;
    UBarragePattern* P=NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile=NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed=100.f;
    P->Projectile->Lifetime=7.f;
    P->Projectile->GravityMode=EBarrageGravityMode::None;
    P->Layers=BarrageIntegrationQA::Create(3);
    const auto Handle=Subsystem->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector);
    if(!TestTrue(TEXT("Scheduled ALL playback starts"),Handle.IsSet())) return false;
    TestEqual(TEXT("Only immediate source active at t=0"),Subsystem->GetProjectileCount(),1);
    for(int32 I=0;I<61;++I) Subsystem->Tick(1.f/60.f);
    TestEqual(TEXT("Second source active after one second"),Subsystem->GetProjectileCount(),2);
    for(int32 I=0;I<30;++I) Subsystem->Tick(1.f/60.f);
    TestEqual(TEXT("ALL gate spawns five after both sources"),Subsystem->GetProjectileCount(),7);
    return true;
}


// Iteration 70. All collision fixtures are created in an isolated transient
// Game World. The editable QA preset and this test share the same source aim.
namespace Barrage70World
{
UBarragePattern* Make(int32 Index)
{
    auto* P=NewObject<UBarragePattern>(GetTransientPackage());
    P->Projectile=NewObject<UBarrageProjectileProfile>(P);
    P->Projectile->Speed=100.f;
    P->Projectile->Lifetime=7.f;
    P->Projectile->GravityMode=EBarrageGravityMode::None;
    P->Projectile->CollisionMode=EBarrageCollisionMode::Disabled;
    P->Layers=BarrageIntegrationQA::Create(Index);
    return P;
}
UBarrageProjectileProfile* NoCollisionChild(UBarragePattern* P)
{
    auto* Child=NewObject<UBarrageProjectileProfile>(P);
    Child->Speed=100.f;
    Child->Lifetime=7.f;
    Child->GravityMode=EBarrageGravityMode::None;
    Child->CollisionMode=EBarrageCollisionMode::Disabled;
    return Child;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70CollisionActual,
    "Barrage.World.IntegrationQA.TargetFacingImpactAndDeathActualCollision",BarrageWorldTests::Flags)
bool FBarrage70CollisionActual::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Real Game World subsystem"),S))return false;
    auto* Target=Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator);
    if(!TestNotNull(TEXT("Blocking target at QA aim point"),Target))return false;
    auto* P=Barrage70World::Make(4);
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    P->Projectile->CollisionChannel=ECC_Visibility;
    P->Projectile->CollisionRadius=5.f;
    auto* Child=Barrage70World::NoCollisionChild(P);
    P->Layers[1].Projectile=Child;
    P->Layers[2].Projectile=Child;
    const auto H=S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector);
    if(!TestTrue(TEXT("World collision playback starts"),H.IsSet()))return false;
    TestEqual(TEXT("Exactly one source at t0"),S->GetProjectileCount(),1);
    int32 Hits=0,ImpactEvents=0;
    for(int32 I=0;I<270;++I)
    {
        S->Tick(1.f/60.f);
        const auto Stats=S->GetFrameStats();
        Hits+=Stats.CollisionHits;
        ImpactEvents+=Stats.ImpactEvents;
    }
    TestEqual(TEXT("Exactly one World collision with the target"),Hits,1);
    TestTrue(TEXT("An impact event was recorded"),ImpactEvents>=1);
    TestEqual(TEXT("Source removed; six Impact plus four Death children remain"),S->GetProjectileCount(),10);
    for(int32 I=0;I<25;++I) S->Tick(1.f/60.f);
    TestEqual(TEXT("Collision/Death chains did not duplicate"),S->GetProjectileCount(),10);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70CollisionDisabled,
    "Barrage.World.IntegrationQA.DisabledCollisionDoesNotInventImpactOrDeath",BarrageWorldTests::Flags)
bool FBarrage70CollisionDisabled::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    if(!TestNotNull(TEXT("Blocking target"),Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator)))return false;
    auto* P=Barrage70World::Make(4);
    if(!TestTrue(TEXT("Collision-disabled source starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    int32 Hits=0;
    for(int32 I=0;I<270;++I) {S->Tick(1.f/60.f);Hits+=S->GetFrameStats().CollisionHits;}
    TestEqual(TEXT("Collision-disabled source cannot register hit"),Hits,0);
    TestEqual(TEXT("No world-only child events"),S->GetProjectileCount(),1);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70CollisionNoTarget,
    "Barrage.World.IntegrationQA.DestroyCollisionWithoutTargetHasNoFalseEvents",BarrageWorldTests::Flags)
bool FBarrage70CollisionNoTarget::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(4);
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    P->Projectile->CollisionRadius=5.f;
    P->Projectile->CollisionChannel=ECC_Visibility;
    if(!TestTrue(TEXT("World playback starts without target"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    int32 Hits=0;
    for(int32 I=0;I<270;++I) {S->Tick(1.f/60.f);Hits+=S->GetFrameStats().CollisionHits;}
    TestEqual(TEXT("No target means no collision"),Hits,0);
    TestEqual(TEXT("No phantom children"),S->GetProjectileCount(),1);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70DenseWorld,
    "Barrage.World.IntegrationQA.DenseRelayThreeTimedWaves",BarrageWorldTests::Flags)
bool FBarrage70DenseWorld::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(5);
    if(!TestTrue(TEXT("Dense scheduled pattern starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    TestEqual(TEXT("Initial wave only"),S->GetProjectileCount(),128);
    for(int32 I=0;I<35;++I)S->Tick(1.f/60.f);
    TestEqual(TEXT("Second wave reached"),S->GetProjectileCount(),384);
    for(int32 I=0;I<35;++I)S->Tick(1.f/60.f);
    TestEqual(TEXT("Third wave reached"),S->GetProjectileCount(),896);
    int32 Peak=0;
    double TotalCpu=0.0,SimulationCpu=0.0,RenderingCpu=0.0;
    for(int32 I=0;I<100;++I)
    {
        S->Tick(1.f/60.f);
        const auto Stats=S->GetFrameStats();
        Peak=FMath::Max(Peak,Stats.ActiveProjectiles);
        TotalCpu+=Stats.FrameMilliseconds;
        SimulationCpu+=Stats.SimulationMilliseconds;
        RenderingCpu+=Stats.RenderingMilliseconds;
    }
    AddInfo(FString::Printf(TEXT("QA70 896-projectile 100-frame World sampling: total=%.3fms simulation=%.3fms render_cpu=%.3fms peak=%d (no GPU measurement; no fixed FPS gate)"),TotalCpu,SimulationCpu,RenderingCpu,Peak));
    TestEqual(TEXT("No unexpected destruction or double-emission"),S->GetProjectileCount(),896);
    TestTrue(TEXT("World held 896 active projectiles"),Peak>=896);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70FanoutWorld,
    "Barrage.World.IntegrationQA.DenseAgeFanoutNoDuplicateTriggers",BarrageWorldTests::Flags)
bool FBarrage70FanoutWorld::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(6);
    if(!TestTrue(TEXT("Age fanout world playback starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    TestEqual(TEXT("64 source shots initially"),S->GetProjectileCount(),64);
    for(int32 I=0;I<40;++I)S->Tick(1.f/60.f);
    TestEqual(TEXT("64 plus 512 children"),S->GetProjectileCount(),576);
    for(int32 I=0;I<60;++I)S->Tick(1.f/60.f);
    TestEqual(TEXT("No duplicate age events during continued playback"),S->GetProjectileCount(),576);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70ConcurrentWorld,
    "Barrage.World.IntegrationQA.ThreeIndependentConcurrentPatternHandles",BarrageWorldTests::Flags)
bool FBarrage70ConcurrentWorld::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(7);
    const auto A=S->StartPatternTracked(P,FTransform(FVector(-1500,0,0)),false,FVector::ZeroVector);
    const auto B=S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector);
    const auto C=S->StartPatternTracked(P,FTransform(FVector(1500,0,0)),false,FVector::ZeroVector);
    if(!TestTrue(TEXT("Three independent pattern handles"),A.IsSet()&&B.IsSet()&&C.IsSet()))return false;
    TestEqual(TEXT("Three first waves"),S->GetProjectileCount(),384);
    for(int32 I=0;I<60;++I)S->Tick(1.f/60.f);
    TestEqual(TEXT("All three patterns reached 384 each"),S->GetProjectileCount(),1152);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70DenseExpiryCleanup,
    "Barrage.World.IntegrationQA.DenseFanoutExpiresWithoutStrandedWatchers",BarrageWorldTests::Flags)
bool FBarrage70DenseExpiryCleanup::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(6);
    if(!TestTrue(TEXT("Dense fanout playback starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    int32 Peak=0;
    for(int32 I=0;I<510;++I)
    {
        S->Tick(1.f/60.f);
        Peak=FMath::Max(Peak,S->GetFrameStats().ActiveProjectiles);
    }
    TestTrue(TEXT("Fanout achieved expected peak"),Peak>=576);
    TestEqual(TEXT("All projectiles expired after last child lifetime"),S->GetProjectileCount(),0);
    const auto Stats=S->GetFrameStats();
    TestEqual(TEXT("No stranded event watchers"),Stats.ObservedProjectiles,0);
    TestEqual(TEXT("No pending children after all lifetimes"),Stats.PendingEventShots,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage70FourDenseInvocations,
    "Barrage.Performance.WorldConcurrentDenseRelayFourInvocations",BarrageWorldTests::Flags)
bool FBarrage70FourDenseInvocations::RunTest(const FString&)
{
    // Performance diagnostics are reported, not asserted against machine-specific FPS.
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(5);
    for(int32 I=0;I<4;++I)
    {
        const auto Handle=S->StartPatternTracked(P,FTransform(FVector(I*2000.f,0,0)),false,FVector::ZeroVector);
        if(!TestTrue(TEXT("Independent high density playback starts"),Handle.IsSet()))return false;
    }
    TestEqual(TEXT("4 x 128 initial wave projectiles"),S->GetProjectileCount(),512);
    int32 Peak=0,PeakBatches=0;
    double Total=0.0,Sim=0.0,Events=0.0,Playback=0.0,Render=0.0;
    for(int32 I=0;I<180;++I)
    {
        S->Tick(1.f/60.f);
        const auto St=S->GetFrameStats();
        Peak=FMath::Max(Peak,St.ActiveProjectiles);
        PeakBatches=FMath::Max(PeakBatches,St.RenderBatches);
        Total+=St.FrameMilliseconds;
        Sim+=St.SimulationMilliseconds;
        Events+=St.EventProcessingMilliseconds;
        Playback+=St.PlaybackMilliseconds;
        Render+=St.RenderingMilliseconds;
    }
    AddInfo(FString::Printf(TEXT("QA70 4x896=3584 concurrent projectiles / 180 frames: CPU=%.3fms simulation=%.3fms events=%.3fms playback=%.3fms render_cpu=%.3fms peak=%d render_batches=%d; timings are non-GPU and non-gating"),Total,Sim,Events,Playback,Render,Peak,PeakBatches));
    TestEqual(TEXT("No duplicates or missing projectiles across 4 invocations"),S->GetProjectileCount(),3584);
    TestTrue(TEXT("All 3584 projectiles reached simultaneous peak"),Peak>=3584);
    return true;
}

// Iteration 73: runtime ALL events correlate on the same stable projectile.
// The World is isolated, and every fixture is provided by the plugin.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73WorldCorrelatedDistanceExpiration,
    "Barrage.World.RuntimeAll.DistanceAndExpirationSameProjectile",BarrageWorldTests::Flags)
bool FBarrage73WorldCorrelatedDistanceExpiration::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Transient World Barrage subsystem"),S))return false;
    auto* P=Barrage70World::Make(10);
    P->Projectile->Lifetime=1.5f;
    P->Projectile->Speed=100.f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if(!TestTrue(TEXT("Correlated World pattern starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    TestEqual(TEXT("Initial eight source projectiles"),S->GetProjectileCount(),8);
    for(int32 Step=0;Step<80;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Distance alone cannot spawn children"),S->GetProjectileCount(),8);
    for(int32 Step=0;Step<12;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Every source expiry completes its own gate, two children each"),S->GetProjectileCount(),16);
    for(int32 Step=0;Step<12;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("No repeat or duplicate ALL firing"),S->GetProjectileCount(),16);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73WorldIncompleteGate,
    "Barrage.World.RuntimeAll.UnreachedDistanceNeverCompletes",BarrageWorldTests::Flags)
bool FBarrage73WorldIncompleteGate::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Subsystem"),S))return false;
    auto* P=Barrage70World::Make(10);
    P->Projectile->Lifetime=1.5f;
    P->Projectile->Speed=100.f;
    P->Layers[1].ActivationBlocks[0].DistanceCm=500.f;
    if(!TestTrue(TEXT("Valid but unsatisfied pattern starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    for(int32 Step=0;Step<180;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("No event from a different projectile can satisfy missing distance"),S->GetProjectileCount(),0);
    TestEqual(TEXT("Observers retired"),S->GetFrameStats().ObservedProjectiles,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73WorldCorrelatedImpactDeath,
    "Barrage.World.RuntimeAll.ImpactAndDeathSameHit",BarrageWorldTests::Flags)
bool FBarrage73WorldCorrelatedImpactDeath::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Subsystem"),S))return false;
    auto* Target=Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator);
    if(!TestNotNull(TEXT("Blocking impact target"),Target))return false;
    auto* P=Barrage70World::Make(11);
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    P->Projectile->CollisionChannel=ECC_Visibility;
    P->Projectile->CollisionRadius=5.f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if(!TestTrue(TEXT("Start targeted correlated pattern"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    int32 Hits=0;
    for(int32 Step=0;Step<270;++Step)
    {
        S->Tick(1.f/60.f);
        Hits+=S->GetFrameStats().CollisionHits;
    }
    TestEqual(TEXT("Exactly one collision"),Hits,1);
    TestEqual(TEXT("Impact AND Death produces exactly six children"),S->GetProjectileCount(),6);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73WorldThreePrerequisites,
    "Barrage.World.RuntimeAll.ThreeEventsSameProjectile",BarrageWorldTests::Flags)
bool FBarrage73WorldThreePrerequisites::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Subsystem"),S))return false;
    auto* Target=Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator);
    if(!TestNotNull(TEXT("World target"),Target))return false;
    auto* P=Barrage70World::Make(12);
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    P->Projectile->CollisionChannel=ECC_Visibility;
    P->Projectile->CollisionRadius=5.f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if(!TestTrue(TEXT("Start three-way gate"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    for(int32 Step=0;Step<180;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Distance alone does not trigger child"),S->GetProjectileCount(),1);
    for(int32 Step=0;Step<100;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Hit and death complete three-event gate exactly once"),S->GetProjectileCount(),4);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73WorldEarlyExpiration,
    "Barrage.World.RuntimeAll.ThreeEventsEarlyExpirationNoMatch",BarrageWorldTests::Flags)
bool FBarrage73WorldEarlyExpiration::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Subsystem"),S))return false;
    auto* Target=Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator);
    if(!TestNotNull(TEXT("World target"),Target))return false;
    auto* P=Barrage70World::Make(12);
    P->Projectile->Lifetime=1.5f; // travels 150cm, satisfies distance, never reaches target
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    P->Projectile->CollisionChannel=ECC_Visibility;
    if(!TestTrue(TEXT("Start incomplete three-way gate"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    for(int32 Step=0;Step<180;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Missing impact/death never fabricates children"),S->GetProjectileCount(),0);
    TestEqual(TEXT("No orphaned watchers"),S->GetFrameStats().ObservedProjectiles,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73WorldCorrelatedFiltered,
    "Barrage.World.RuntimeAll.CompletedGateEveryNthFilter",BarrageWorldTests::Flags)
bool FBarrage73WorldCorrelatedFiltered::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Subsystem"),S))return false;
    auto* P=Barrage70World::Make(10);
    P->Projectile->Lifetime=1.5f;
    FBarrageActivationBlock Filter;
    Filter.BlockId=FGuid::NewGuid();
    Filter.Kind=EBarrageActivationBlockKind::Filter;
    Filter.EveryNth=2;
    P->Layers[1].ActivationBlocks.Add(Filter);
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if(!TestTrue(TEXT("Filtered gate compiles and starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    for(int32 Step=0;Step<100;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Every other completed gate: four times two children"),S->GetProjectileCount(),8);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage73WorldInvocationIsolation,
    "Barrage.World.RuntimeAll.MultiplePatternInvocationsIsolated",BarrageWorldTests::Flags)
bool FBarrage73WorldInvocationIsolation::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Subsystem"),S))return false;
    auto* P=Barrage70World::Make(10);
    P->Projectile->Lifetime=1.5f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if(!TestTrue(TEXT("First invocation"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    if(!TestTrue(TEXT("Second invocation"),S->StartPatternTracked(P,FTransform(FVector(200,0,0)),false,FVector::ZeroVector).IsSet()))return false;
    TestEqual(TEXT("Two invocations each own eight sources"),S->GetProjectileCount(),16);
    for(int32 Step=0;Step<100;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Each invocation emits sixteen children without cross-talk"),S->GetProjectileCount(),32);
    return true;
}
// Iteration 74: the exact editable negative/filtered presets run in a real
// transient Game World. They must not rely on Editor proxy state.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74WorldUnreachedFixture,
    "Barrage.World.RuntimeAll.QA74UnreachableDistanceRetiresCleanly",BarrageWorldTests::Flags)
bool FBarrage74WorldUnreachedFixture::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Transient subsystem"),S))return false;
    auto* P=Barrage70World::Make(13);
    P->Projectile->Lifetime=1.5f;
    if(!TestTrue(TEXT("Negative fixture starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    for(int32 Step=0;Step<180;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("No children from an unreached threshold"),S->GetProjectileCount(),0);
    TestEqual(TEXT("No leaked observers"),S->GetFrameStats().ObservedProjectiles,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74WorldFilteredFixture,
    "Barrage.World.RuntimeAll.QA74EverySecondCompletedGate",BarrageWorldTests::Flags)
bool FBarrage74WorldFilteredFixture::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Transient subsystem"),S))return false;
    auto* P=Barrage70World::Make(15);
    P->Projectile->Lifetime=1.5f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if(!TestTrue(TEXT("Every-Nth fixture starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    for(int32 Step=0;Step<100;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Four of eight completed gates emit two children"),S->GetProjectileCount(),8);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage74WorldMissFixture,
    "Barrage.World.RuntimeAll.QA74TargetMissCannotActivate",BarrageWorldTests::Flags)
bool FBarrage74WorldMissFixture::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Transient subsystem"),S))return false;
    auto* Target=Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator);
    if(!TestNotNull(TEXT("Blocking target"),Target))return false;
    auto* P=Barrage70World::Make(14);
    P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
    P->Projectile->CollisionChannel=ECC_Visibility;
    P->Projectile->CollisionRadius=5.f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if(!TestTrue(TEXT("Miss scenario starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    for(int32 Step=0;Step<270;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Source still flying, no child activation"),S->GetProjectileCount(),1);
    return true;
}
// Iteration 72 verifies that scheduled totals are not mistaken for live
// occupancy and that short-lived high-density waves fully retire.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage72WorldChurn,
    "Barrage.World.IntegrationQA.ShortLifeChurnAndRetirement",BarrageWorldTests::Flags)
bool FBarrage72WorldChurn::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(8);
    P->Projectile->Lifetime=1.5f;
    if(!TestTrue(TEXT("Churn starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    TestEqual(TEXT("512 initially alive"),S->GetProjectileCount(),512);
    int32 Peak=512;
    for(int32 I=0;I<110;++I)
    {
        S->Tick(1.f/60.f);
        Peak=FMath::Max(Peak,S->GetProjectileCount());
    }
    TestTrue(TEXT("Churn experiences multiple overlapping waves"),Peak>=1024);
    TestTrue(TEXT("Lifetime stops first wave accumulating indefinitely"),Peak<=2048);
    for(int32 I=0;I<170;++I)S->Tick(1.f/60.f);
    TestEqual(TEXT("All short-life projectiles retired"),S->GetProjectileCount(),0);
    const auto Stats=S->GetFrameStats();
    TestEqual(TEXT("No lingering event observers"),Stats.ObservedProjectiles,0);
    TestEqual(TEXT("No pending event spawns"),Stats.PendingEventShots,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage72WorldSeparated,
    "Barrage.World.IntegrationQA.ShortLifeSeparatedPeakVsTotal",BarrageWorldTests::Flags)
bool FBarrage72WorldSeparated::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("World subsystem"),S))return false;
    auto* P=Barrage70World::Make(9);
    P->Projectile->Lifetime=1.5f;
    if(!TestTrue(TEXT("Peak-separated pattern starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet()))return false;
    int32 Peak=S->GetProjectileCount();
    TestEqual(TEXT("First 1024 shot wave"),Peak,1024);
    for(int32 I=0;I<300;++I)
    {
        S->Tick(1.f/60.f);
        Peak=FMath::Max(Peak,S->GetProjectileCount());
    }
    TestTrue(TEXT("No lost wave"),Peak>=1024);
    // The three waves are each 1.5 seconds apart and should never
    // accumulate like three 7-second lifetime waves would.
    TestTrue(TEXT("Peak live is bounded near a single wave"),Peak<=2048);
    TestEqual(TEXT("All 3072 emissions eventually expired"),S->GetProjectileCount(),0);
    TestEqual(TEXT("No pending event spawns"),S->GetFrameStats().PendingEventShots,0);
    return true;
}
// Iteration 75: finite same-projectile correlation windows, exercised in a
// transient Game World at two simulation step sizes. No Editor target proxy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WorldWindowPass60,
    "Barrage.World.RuntimeAll.WindowAcceptsAt60Hz",BarrageWorldTests::Flags)
bool FBarrage75WorldWindowPass60::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World subsystem"),S)) return false;
    auto* P=Barrage70World::Make(16);
    P->Projectile->Lifetime=1.5f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if (!TestTrue(TEXT("Window pass starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet())) return false;
    for (int32 Step=0;Step<110;++Step) S->Tick(1.f/60.f);
    TestEqual(TEXT("Eight completed gates emit sixteen children"),S->GetProjectileCount(),16);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WorldWindowReject60,
    "Barrage.World.RuntimeAll.WindowRejectsAt60Hz",BarrageWorldTests::Flags)
bool FBarrage75WorldWindowReject60::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World subsystem"),S)) return false;
    auto* P=Barrage70World::Make(17);
    P->Projectile->Lifetime=1.5f;
    if (!TestTrue(TEXT("Window rejection starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet())) return false;
    for (int32 Step=0;Step<110;++Step) S->Tick(1.f/60.f);
    TestEqual(TEXT("Window expiration emits zero children"),S->GetProjectileCount(),0);
    TestEqual(TEXT("No remaining observed source projectiles"),S->GetFrameStats().ObservedProjectiles,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WorldWindowPass120,
    "Barrage.World.RuntimeAll.WindowAcceptsAt120Hz",BarrageWorldTests::Flags)
bool FBarrage75WorldWindowPass120::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World subsystem"),S)) return false;
    auto* P=Barrage70World::Make(16);
    P->Projectile->Lifetime=1.5f;
    P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
    if (!TestTrue(TEXT("Window pass starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet())) return false;
    for (int32 Step=0;Step<220;++Step) S->Tick(1.f/120.f);
    TestEqual(TEXT("120Hz same sixteen children"),S->GetProjectileCount(),16);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage75WorldWindowReject120,
    "Barrage.World.RuntimeAll.WindowRejectsAt120Hz",BarrageWorldTests::Flags)
bool FBarrage75WorldWindowReject120::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if (!TestNotNull(TEXT("World subsystem"),S)) return false;
    auto* P=Barrage70World::Make(17);
    P->Projectile->Lifetime=1.5f;
    if (!TestTrue(TEXT("Window rejection starts"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet())) return false;
    for (int32 Step=0;Step<220;++Step) S->Tick(1.f/120.f);
    TestEqual(TEXT("120Hz zero child emissions"),S->GetProjectileCount(),0);
    return true;
}


// Iteration 76: two source projectiles diverge. One hits the World target and
// dies; the second misses and expires. Invocation scope may combine them,
// while legacy per-projectile scope must not.
namespace Barrage76World
{
    UBarragePattern* Make(int32 Preset)
    {
        auto* P=Barrage70World::Make(Preset);
        P->Projectile->CollisionMode=EBarrageCollisionMode::Destroy;
        P->Projectile->CollisionChannel=ECC_Visibility;
        P->Projectile->CollisionRadius=5.f;
        P->Layers[1].Projectile=Barrage70World::NoCollisionChild(P);
        return P;
    }
    bool Run(BarrageWorldTests::FWorldFixture& Fixture,UBarragePattern* P,float Step,
        int32& OutHits,int32& OutLive)
    {
        auto* S=Fixture.GetBarrage();
        if (!S || !Fixture.World) return false;
        if (!Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator))return false;
        if (!S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet())return false;
        OutHits=0;
        const int32 Steps=FMath::CeilToInt(7.25f/Step);
        for(int32 I=0;I<Steps;++I)
        {
            S->Tick(Step);
            OutHits+=S->GetFrameStats().CollisionHits;
        }
        OutLive=S->GetProjectileCount();
        return true;
    }
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WorldInvocation60,
    "Barrage.World.InvocationAll.MixedSourceEventsAt60Hz",BarrageWorldTests::Flags)
bool FBarrage76WorldInvocation60::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    int32 Hits=0,Live=0;
    if(!TestTrue(TEXT("World fixture runs"),Barrage76World::Run(Fixture,Barrage76World::Make(18),1.f/60.f,Hits,Live)))return false;
    TestEqual(TEXT("One source hits World target"),Hits,1);
    TestEqual(TEXT("Invocation-wide gate emits 4 children once"),Live,4);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WorldInvocation120,
    "Barrage.World.InvocationAll.MixedSourceEventsAt120Hz",BarrageWorldTests::Flags)
bool FBarrage76WorldInvocation120::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    int32 Hits=0,Live=0;
    if(!TestTrue(TEXT("World fixture runs"),Barrage76World::Run(Fixture,Barrage76World::Make(18),1.f/120.f,Hits,Live)))return false;
    TestEqual(TEXT("One source hits World target"),Hits,1);
    TestEqual(TEXT("120Hz same 4 children"),Live,4);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WorldInvocationReject,
    "Barrage.World.InvocationAll.ShortWindowRejectsMixedEvents",BarrageWorldTests::Flags)
bool FBarrage76WorldInvocationReject::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    int32 Hits=0,Live=0;
    if(!TestTrue(TEXT("World fixture runs"),Barrage76World::Run(Fixture,Barrage76World::Make(19),1.f/60.f,Hits,Live)))return false;
    TestEqual(TEXT("Only impact source hits"),Hits,1);
    TestEqual(TEXT("Short aggregate window rejects"),Live,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WorldLegacyScope,
    "Barrage.World.InvocationAll.SameProjectileNegativeWorld",BarrageWorldTests::Flags)
bool FBarrage76WorldLegacyScope::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    int32 Hits=0,Live=0;
    if(!TestTrue(TEXT("World fixture runs"),Barrage76World::Run(Fixture,Barrage76World::Make(20),1.f/60.f,Hits,Live)))return false;
    TestEqual(TEXT("Target still hit by one source"),Hits,1);
    TestEqual(TEXT("Legacy same-projectile gate never combines sources"),Live,0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage76WorldTwoInvocations,
    "Barrage.World.InvocationAll.TwoInvocationsIndependent",BarrageWorldTests::Flags)
bool FBarrage76WorldTwoInvocations::RunTest(const FString&)
{
    BarrageWorldTests::FWorldFixture Fixture;
    auto* S=Fixture.GetBarrage();
    if(!TestNotNull(TEXT("Subsystem"),S))return false;
    if(!TestNotNull(TEXT("World target"),Fixture.World->SpawnActor<ABarrageWorldTestTarget>(FVector(0,400,0),FRotator::ZeroRotator)))return false;
    auto* P=Barrage76World::Make(18);
    TestTrue(TEXT("First invocation"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet());
    TestTrue(TEXT("Second invocation"),S->StartPatternTracked(P,FTransform::Identity,false,FVector::ZeroVector).IsSet());
    for(int32 Step=0;Step<440;++Step)S->Tick(1.f/60.f);
    TestEqual(TEXT("Two independent shared gates produce eight children"),S->GetProjectileCount(),8);
    return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
