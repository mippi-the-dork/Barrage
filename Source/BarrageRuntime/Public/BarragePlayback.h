#pragma once
#include "CoreMinimal.h"
#include "BarrageAssets.h"
#include "BarrageSimulation.h"
#include "BarragePlayback.generated.h"

// Compiled schedules contain no per-projectile UObjects. The few asset references are held by
// a UPROPERTY array in the WorldSubsystem so scheduled attacks remain GC-safe.
USTRUCT()
struct BARRAGERUNTIME_API FBarrageScheduledShot
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<UBarrageProjectileProfile> Profile = nullptr;
    FVector WorldPosition = FVector::ZeroVector;
    FVector WorldDirection = FVector::ForwardVector;
    FVector AuthoredWorldDirection = FVector::ForwardVector; // final Initial Direction, before target aiming
    float AimStrength = 0.0f; // 0 disables target aiming; resolved at spawn for moving targets
    FVector OrbitCenter = FVector::ZeroVector;
    FVector OrbitAxis = FVector::UpVector;
    double FireTime = 0.0;
    float OrbitDegreesPerSecond = 0.0f;
    float OrbitReleaseAgeSeconds = 0.0f;
    int32 LayerIndex = INDEX_NONE; // index into Pattern->Layers; legacy root is INDEX_NONE
    int32 InvocationId = 0; // unique per Pattern invocation, including Sequence repeats
    int32 OriginalOrdinal = INDEX_NONE;
    int32 AnchorIndex = INDEX_NONE; // remapped to sorted index during Finalize
    bool bGroupOrbit = false;
    FVector GroupTravelVelocity = FVector::ZeroVector;
    float GroupTurnRateDegrees = 0.0f;
    float GroupReleaseSeconds = 0.0f;
    float GroupClockOffsetSeconds = 0.0f;
    float GroupReferenceRadiusCm = 0.0f; // Maximum authored formation radius: shared Distance clock.
    int32 GroupIdentity = INDEX_NONE;
    bool bOrbit = false;
    bool bStationary = false;
    bool bCurved = false;
    FBarrageMotionProgram MotionProgram;
    FVector TrackerTargetPosition = FVector::ZeroVector;
    bool bHasTrackerTarget = false;
    float StationaryReleaseAgeSeconds = 0.0f;
    float MovementTransitionAgeSeconds = 0.0f;
    EBarrageTransitionMovement MovementTransitionTo = EBarrageTransitionMovement::Profile;
    float TransitionTurnRateDegrees = 0.0f;
};

// An event rule is compiled into relative-space shots. It is activated only by
// runtime simulation events from the matching source layer and Pattern invocation.
// Template shots are copied to a bounded pending queue, never created as Actors.
USTRUCT()
struct BARRAGERUNTIME_API FBarrageEventLayer
{
    GENERATED_BODY()
    EBarrageLayerActivation Activation = EBarrageLayerActivation::AfterProjectileDistance;
    int32 InvocationId = 0;
    int32 SourceLayerIndex = INDEX_NONE;
    int32 LayerIndex = INDEX_NONE;
    float DistanceCm = 0.0f;
    float StartDelaySeconds = 0.0f;
    int32 EveryNth = 1; // per event rule, in event arrival order
    // ALL rule mask always belongs to one compiled source Layer and invocation.
    // The scope selects stable-handle ownership or one invocation-wide aggregate.
    uint64 CorrelatedAllMask = 0; // zero means independent ANY event
    EBarrageCorrelationScope CorrelationScope = EBarrageCorrelationScope::SameProjectile;
    float MaxCorrelationWindowSeconds = 0.0f; // zero preserves unlimited correlation
    int32 CorrelatedAllOrdinalRule = INDEX_NONE; // shared EveryNth counter for completed ALL sets
    UPROPERTY() TArray<FBarrageScheduledShot> TemplateShots;
};

USTRUCT()
struct BARRAGERUNTIME_API FBarragePendingEventShot
{
    GENERATED_BODY()
    UPROPERTY() FBarrageScheduledShot Shot;
    FVector Origin = FVector::ZeroVector; // captured at the event, not a moving parent
    double FireTime = 0.0;
};

// Plain value state allocated only for projectiles having event dependents.
struct BARRAGERUNTIME_API FBarrageObservedProjectile
{
    FBarrageProjectileHandle Handle;
    int32 InvocationId = 0;
    int32 LayerIndex = INDEX_NONE;
    FVector LastPosition = FVector::ZeroVector;
    double DistanceTraveledCm = 0.0;
    uint64 FiredRules = 0;
    // Indexed by correlated gate's first rule. Only allocated for a projectile
    // that actually receives a runtime ALL event. One timestamp per gate.
    TMap<int32, double> FirstCorrelatedEventTimes;
};

// Transient once-per-invocation runtime correlation, keyed by the first rule
// index (which is unique across invocation compilation, including repeats).
struct BARRAGERUNTIME_API FBarrageInvocationGateState
{
    uint64 FiredMask = 0;
    double FirstEventTime = 0.0;
    bool bHasFirstEvent = false;
    bool bCompleted = false;
};

USTRUCT()
struct BARRAGERUNTIME_API FBarrageActivePlayback
{
    GENERATED_BODY()
    UPROPERTY() TArray<FBarrageScheduledShot> Shots;
    UPROPERTY() TArray<FBarrageProjectileHandle> SpawnedHandles;
    UPROPERTY() TArray<FBarrageEventLayer> EventLayers;
    UPROPERTY() TArray<FBarragePendingEventShot> PendingEventShots;
    TArray<FBarrageObservedProjectile> ObservedProjectiles;
    TMap<int32, FBarrageInvocationGateState> InvocationGates;
    TArray<int32> EventRuleOrdinals; // sparse runtime counters; no projectile-local overhead
    int32 NextInvocationId = 0;
    int32 EventShotsEmitted = 0;
    int32 NextEventGroupIdentity = -2; // distinct group per runtime event occurrence (-1 means invalid)
    int32 MaxEventShots = 50000; // cap includes actual children across every trigger
    TWeakObjectPtr<AActor> SourceActor;
    TWeakObjectPtr<AActor> TrackerTargetActor;
    bool bIgnoreSourceForCollision = true;
    double ElapsedSeconds = 0.0;
    int32 NextShot = 0;
    int32 Id = 0;
};

// Shared compiler used by Blueprints, sequences and native automation tests.
class BARRAGERUNTIME_API FBarragePatternCompiler
{
public:
    static bool CompilePattern(const UBarragePattern* Pattern, const FTransform& Transform,
        bool bHasTarget, const FVector& TargetWorld, FBarrageActivePlayback& Out,
        int32 Budget = 50000);
    static bool CompileSequence(const UBarrageSequence* Sequence, const FTransform& Transform,
        bool bHasTarget, const FVector& TargetWorld, FBarrageActivePlayback& Out,
        int32 Budget = 50000);
private:
    static bool AppendPattern(const UBarragePattern* Pattern, const FTransform& Transform,
        bool bHasTarget, const FVector& TargetWorld, double Delay, FBarrageActivePlayback& Out, int32 Budget);
    static void Finalize(FBarrageActivePlayback& Out);
};
