#include "BarragePatternPreviewModel.h"
#include "BarrageAimMath.h"
#include "BarrageAssets.h"
#include "BarrageFormationStack.h"
#include "BarrageEmissionStack.h"
#include "BarrageStackPrograms.h"

FVector FBarragePreviewTarget::PositionAt(double Seconds) const
{
    if (!bEnabled || !bPingPong || HalfRangeCm <= 0.0f || SpeedCmPerSecond <= 0.0f)
        return Center;
    const double Range = static_cast<double>(HalfRangeCm);
    const double Period = 4.0 * Range / SpeedCmPerSecond;
    const double Phase = FMath::Fmod(FMath::Max(0.0, Seconds), Period) / Period;
    // Start at the left endpoint and traverse the same arch in both directions.
    const double X = Phase < 0.5 ? -Range + 4.0 * Range * Phase : 3.0 * Range - 4.0 * Range * Phase;
    const double Z = ArcHeightCm * (1.0 - FMath::Square(X / Range));
    return Center + FVector(X, 0.0, Z);
}

FVector FBarragePreviewTarget::VelocityAt(double Seconds) const
{
    if (!bEnabled || !bPingPong || HalfRangeCm <= 0.0f || SpeedCmPerSecond <= 0.0f)
        return FVector::ZeroVector;
    const double Period = 4.0 * HalfRangeCm / SpeedCmPerSecond;
    const double Phase = FMath::Fmod(FMath::Max(0.0, Seconds), Period) / Period;
    const double VX = Phase < 0.5 ? double(SpeedCmPerSecond) : -double(SpeedCmPerSecond);
    const double Offset = PositionAt(Seconds).X - Center.X;
    return FVector(VX, 0.0, -2.0 * ArcHeightCm * Offset * VX / FMath::Square(double(HalfRangeCm)));
}

bool FBarragePreviewTarget::ContainsPoint(const FVector& WorldPoint, double Seconds, double ShotRadiusCm) const
{
    if (!bEnabled) return false;
    const FVector Local = WorldPoint - PositionAt(Seconds);
    const double Radius = FMath::Max(1.0, double(CapsuleRadiusCm)) + FMath::Max(0.0, ShotRadiusCm);
    const double Segment = FMath::Max(0.0, double(CapsuleHalfHeightCm) - FMath::Max(1.0, double(CapsuleRadiusCm)));
    const FVector Closest(0.0, 0.0, FMath::Clamp(Local.Z, -Segment, Segment));
    return FVector::DistSquared(Local, Closest) <= Radius * Radius;
}

bool FBarragePreviewTarget::SegmentHits(const FVector& From, const FVector& To, double FromTime, double ToTime, double ShotRadiusCm) const
{
    if (!bEnabled) return false;
    // Temporal subdivision captures crossings between frames without World queries.
    // More subdivisions are needed for fast shots; bound work per projectile.
    const double Chord = FVector::Distance(From, To);
    const int32 Steps = FMath::Clamp(FMath::CeilToInt(Chord / FMath::Max(4.0, double(CapsuleRadiusCm) * 0.5)), 1, 32);
    for (int32 I = 0; I <= Steps; ++I)
    {
        const double Alpha = double(I) / Steps;
        if (ContainsPoint(FMath::Lerp(From, To, Alpha), FMath::Lerp(FromTime, ToTime, Alpha), ShotRadiusCm))
            return true;
    }
    return false;
}

namespace
{
    FLinearColor LayerPalette(int32 Index)
    {
        static const FLinearColor Colors[] = {
            FLinearColor(1.0f, 0.67f, 0.27f), FLinearColor(0.48f, 0.94f, 0.58f),
            FLinearColor(0.92f, 0.48f, 0.95f), FLinearColor(1.0f, 0.45f, 0.50f),
            FLinearColor(0.52f, 0.69f, 1.0f), FLinearColor(0.88f, 0.91f, 0.42f)
        };
        return Colors[Index % UE_ARRAY_COUNT(Colors)];
    }
}

FLinearColor FBarragePatternPreviewModel::GetLayerColor(const UBarragePattern* Pattern, int32 LayerIndex)
{
    if (!Pattern) return FLinearColor::White;
    if (LayerIndex == INDEX_NONE) return FLinearColor::White;
    if (!Pattern->Layers.IsValidIndex(LayerIndex)) return FLinearColor::White;
    const FBarragePatternLayer& Layer = Pattern->Layers[LayerIndex];
    return Layer.bOverridePreviewColor ? Layer.PreviewColor : LayerPalette(LayerIndex);
}

void FBarragePatternPreviewModel::Reset()
{
    Points.Reset();
    TrackedGroupPaths.Reset();
    ReentryGroupPaths.Reset();
    ImpactTimes.Reset();
    Duration = 0.0;
    FlightDuration = 0.0;
    bValid = false;
    bTruncated = false;
    bHasUnsupportedGravity = false;
    EmissionBounds = FBox(EForceInit::ForceInit);
    FlightBounds = FBox(EForceInit::ForceInit);
    Message = TEXT("Add an enabled layer and assign a Projectile Profile.");
}

bool FBarragePatternPreviewModel::Rebuild(const UBarragePattern* Pattern, int32 MaxEmissions)
{
    Reset();
    if (!::IsValid(Pattern) || MaxEmissions < 1 || MaxEmissions > 50000)
    {
        Message = TEXT("Invalid Pattern or preview budget.");
        return false;
    }

    FBarrageActivePlayback Playback;
    bool bAim = false;
    for (const FBarragePatternLayer& Layer : Pattern->Layers)
    {
        bAim |= Layer.Settings.bAimAtTarget;
        bAim |= Layer.MotionBlocks.ContainsByPredicate([](const FBarrageMotionBlock& B)
            { return B.Kind == EBarrageMotionBlockKind::Tracker; });
    }
    const FVector PreviewTarget = Target.bEnabled ? Target.PositionAt(0.0) : FVector(500.0, 0.0, 0.0);
    if (!FBarragePatternCompiler::CompilePattern(Pattern, FTransform::Identity,
        bAim, PreviewTarget, Playback, MaxEmissions))
    {
        // Surface specific Block errors before falling back to a general
        // dependency/profile/budget message. Preview and production still share
        // one compiler; this extra pass runs ONLY after compilation fails.
        for (const FBarragePatternLayer& Layer : Pattern->Layers)
        {
            if (!Layer.bEnabled) continue;
            FString StackError;
            FBarrageMotionProgram ValidMotion;
            if (!FBarrageStackPrograms::ValidateActivation(Layer,&StackError) ||
                !FBarrageStackPrograms::CompileMotion(Layer,ValidMotion,&StackError))
            {
                Message=FString::Printf(TEXT("Layer '%s': %s"),*Layer.Name,*StackError);
                return false;
            }
            FBarragePatternLayer Input=Layer;
            Input.Settings.Emission=EBarrageEmissionMode::Instant;
            TArray<FBarragePatternEmission> DiagnosticShots;
            FString Diagnostic;
            const bool bGeometryOk=FBarrageFormationStackCompiler::Generate(
                Input,DiagnosticShots,MaxEmissions,bAim,PreviewTarget,&Diagnostic);
            if (!bGeometryOk)
            {
                Message=FString::Printf(TEXT("Layer '%s': %s"),*Layer.Name,
                    Diagnostic.IsEmpty()?TEXT("Invalid formation parameters or sample budget."):*Diagnostic);
                return false;
            }
            if (!FBarrageEmissionStackCompiler::Apply(Layer,DiagnosticShots,MaxEmissions,&Diagnostic))
            {
                Message=FString::Printf(TEXT("Layer '%s': %s"),*Layer.Name,*Diagnostic);
                return false;
            }
        }
        Message = TEXT("Cannot generate preview: check enabled layers, profiles, activation dependencies/cycles, or total emission budget.");
        return false;
    }

    // The production compiler owns formation and modifier geometry. Do not
    // reimplement Wave, Alternating, Mirror or Angular Gap in the preview.
    // Expand deterministic projectile events against the same compiled shots.
    // This is analytic only: world collision and explicit destruction remain PIE-only.
    Points.Reserve(FMath::Min(MaxEmissions, Playback.Shots.Num() + 64));
    TArray<int32> InvocationIds;
    InvocationIds.Reserve(Points.Max());
    auto AddPoint = [&](const FBarrageScheduledShot& Shot, double AbsoluteTime,
                        const FVector& Origin, int32 AnchorIndex) -> int32
    {
        FBarragePreviewPoint& P = Points.AddDefaulted_GetRef();
        P.Position = Shot.WorldPosition + Origin;
        P.RelativeAnchorOffset = Shot.WorldPosition;
        P.Direction = Shot.WorldDirection;
        if (Shot.AimStrength > 0.0f && AnchorIndex == INDEX_NONE)
        {
            const FVector TargetAtSpawn = Target.bEnabled ? Target.PositionAt(AbsoluteTime) : Shot.TrackerTargetPosition;
            const FVector Toward = (TargetAtSpawn - P.Position).GetSafeNormal(UE_SMALL_NUMBER, Shot.AuthoredWorldDirection);
            P.Direction = BarrageAimMath::BlendDirections(Shot.AuthoredWorldDirection, Toward, Shot.AimStrength);
        }
        P.FireTime = AbsoluteTime;
        P.OrbitCenter = Shot.OrbitCenter + Origin;
        P.bGroupOrbit = Shot.bGroupOrbit;
        P.GroupIdentity = Shot.GroupIdentity;
        P.GroupTravelVelocity = Shot.GroupTravelVelocity;
        P.GroupTurnRateDegrees = Shot.GroupTurnRateDegrees;
        P.GroupReleaseSeconds = Shot.GroupReleaseSeconds;
        P.GroupClockOffsetSeconds = Shot.GroupClockOffsetSeconds;
        P.GroupReferenceRadiusCm = Shot.GroupReferenceRadiusCm;
        P.OrbitAxis = Shot.OrbitAxis;
        P.OrbitDegreesPerSecond = Shot.OrbitDegreesPerSecond;
        P.OrbitReleaseSeconds = Shot.OrbitReleaseAgeSeconds;
        P.StationaryReleaseAgeSeconds = Shot.StationaryReleaseAgeSeconds;
        P.MotionProgram = Shot.MotionProgram;
        P.TrackerTargetPosition = Shot.TrackerTargetPosition;
        P.bHasTrackerTarget = Shot.bHasTrackerTarget;
        P.MovementTransitionAgeSeconds = Shot.MovementTransitionAgeSeconds;
        P.MovementTransitionTo = Shot.MovementTransitionTo;
        P.TransitionTurnRateDegrees = Shot.TransitionTurnRateDegrees;
        P.bOrbit = Shot.bOrbit;
        P.bCurved = Shot.bCurved;
        P.LayerIndex = Shot.LayerIndex;
        P.AnchorIndex = AnchorIndex;
        P.bAnchored = AnchorIndex != INDEX_NONE;
        if (Shot.Profile)
        {
            P.Speed = Shot.bStationary ? 0.0f : Shot.Profile->Speed;
            P.Lifetime = Shot.Profile->Lifetime;
            P.CollisionMode = Shot.Profile->CollisionMode;
            P.CollisionRadiusCm = Shot.Profile->CollisionRadius;
            P.ReleaseSpeed = Shot.Profile->Speed;
            P.ReleaseGravityMode = Shot.Profile->GravityMode;
            P.GravityMode = (Shot.bStationary || Shot.bCurved) ? EBarrageGravityMode::None : Shot.Profile->GravityMode;
            P.ConstantAcceleration = Shot.Profile->ConstantAcceleration;
            bHasUnsupportedGravity |= (P.MotionProgram.NumPhases>1 &&
                (P.ReleaseGravityMode==EBarrageGravityMode::ProviderAtSpawn ||
                 P.ReleaseGravityMode==EBarrageGravityMode::ProviderContinuous)) ||
                P.GravityMode == EBarrageGravityMode::ProviderAtSpawn ||
                P.GravityMode == EBarrageGravityMode::ProviderContinuous ||
                (P.StationaryReleaseAgeSeconds > 0.0f &&
                (P.ReleaseGravityMode == EBarrageGravityMode::ProviderAtSpawn ||
                 P.ReleaseGravityMode == EBarrageGravityMode::ProviderContinuous)) ||
                (P.MovementTransitionAgeSeconds > 0.0f && P.MovementTransitionTo == EBarrageTransitionMovement::Profile &&
                 (P.ReleaseGravityMode == EBarrageGravityMode::ProviderAtSpawn ||
                  P.ReleaseGravityMode == EBarrageGravityMode::ProviderContinuous));
        }
        P.ActiveColor = GetLayerColor(Pattern, P.LayerIndex);
        InvocationIds.Add(Shot.InvocationId);
        ImpactTimes.Add(-1.0);
        return Points.Num()-1;
    };

    for (const FBarrageScheduledShot& Shot : Playback.Shots)
        AddPoint(Shot, Shot.FireTime, FVector::ZeroVector, Shot.AnchorIndex);
    // Original schedule anchor indices are already sorted/remapped by the compiler.
    // The authored emission view places parent-relative shots at their parent's
    // initial position; Travel evaluates the parent's moving position instead.
    for (int32 I=0; I<Points.Num(); ++I)
        if (Points[I].bAnchored && Points.IsValidIndex(Points[I].AnchorIndex))
            Points[I].Position += Points[Points[I].AnchorIndex].Position;

    bool bEstimatedEvents=false;
    // Ordinals are owned by event rules, not by individual source projectiles.
    TArray<int32> PreviewEventOrdinals;
    PreviewEventOrdinals.Init(0, Playback.EventLayers.Num());
    bool bNeedsPIE=false;
    bool bDisabledCollisionPrerequisite=false;
    bool bDistanceApproximationCapped=false;
    int32 NextPreviewEventGroupIdentity = -2;
    const double EventSampleStep = 1.0/60.0;
    const double MaximumEventTravelSeconds = 20.0;
    // First observed occurrence per compiled rule. Gate identity (first rule
    // index) is unique for each Layer and Pattern invocation. Deferred until
    // all currently known sources are examined so source iteration order does
    // not confuse chronological first/last prerequisite selection.
    struct FInvocationPreviewEvent
    {
        int32 RuleIndex = INDEX_NONE;
        double Time = 0.0;
        FVector Position = FVector::ZeroVector;
    };
    TMap<int32, TMap<int32, FInvocationPreviewEvent>> InvocationGateEvents;
    TSet<int32> CompletedInvocationGates;
    // Source shots can themselves come from an event. Breadth-first expansion
    // processes dependent chains without recursion and obeys a hard shot budget.
    for (int32 SourceIndex=0; SourceIndex<Points.Num(); ++SourceIndex)
    {
        if (Points.Num() >= MaxEmissions) { bTruncated = true; break; }
        const FBarragePreviewPoint Source = Points[SourceIndex];
        if (Source.Lifetime <= 0.0f || !FMath::IsFinite(Source.Lifetime)) continue;
        // One earliest hit per source; evaluated once and shared by dependent rules.
        if (Target.bEnabled && Source.CollisionMode != EBarrageCollisionMode::Disabled &&
            SourceIndex < 512 && ImpactTimes.IsValidIndex(SourceIndex) && ImpactTimes[SourceIndex] < 0.0)
        {
            const double EndAge = FMath::Min(8.0, double(Source.Lifetime));
            constexpr double HitStep = 1.0 / 60.0;
            FVector Previous = EvaluatePosition(SourceIndex, Source.FireTime);
            if (Target.ContainsPoint(Previous, Source.FireTime, Source.CollisionRadiusCm)) ImpactTimes[SourceIndex] = Source.FireTime;
            else
            {
                for (int32 Step = 1; Step <= FMath::CeilToInt(EndAge / HitStep); ++Step)
                {
                    const double T = Source.FireTime + FMath::Min(EndAge, Step * HitStep);
                    const FVector Current = EvaluatePosition(SourceIndex, T);
                    if (Target.SegmentHits(Previous, Current, T - HitStep, T, Source.CollisionRadiusCm))
                    {
                        ImpactTimes[SourceIndex] = T;
                        break;
                    }
                    Previous = Current;
                }
            }
        }
        struct FPreviewObservedEvent
        {
            int32 RuleIndex = INDEX_NONE;
            double Time = 0.0;
            FVector Position = FVector::ZeroVector;
        };
        TArray<FPreviewObservedEvent, TInlineAllocator<8>> ObservedEvents;
        // Observe all prerequisites before emitting anything. Each source point
        // corresponds to one projectile in one invocation, matching World ownership.
        for (int32 RuleIndex = 0; RuleIndex < Playback.EventLayers.Num(); ++RuleIndex)
        {
            const FBarrageEventLayer& Rule = Playback.EventLayers[RuleIndex];
            if (Rule.InvocationId != InvocationIds[SourceIndex] || Rule.SourceLayerIndex != Source.LayerIndex) continue;
            if (Rule.Activation == EBarrageLayerActivation::OnProjectileDeath ||
                Rule.Activation == EBarrageLayerActivation::OnProjectileImpact)
                bNeedsPIE = true; // proxy is never an authoritative World collision
            if (Rule.Activation == EBarrageLayerActivation::OnProjectileImpact &&
                Source.CollisionMode == EBarrageCollisionMode::Disabled)
                bDisabledCollisionPrerequisite = true;
            double EventTime = 0.0;
            FVector EventPosition = FVector::ZeroVector;
            bool bTriggered = false;
            if (Rule.Activation == EBarrageLayerActivation::OnProjectileImpact &&
                ImpactTimes.IsValidIndex(SourceIndex) && ImpactTimes[SourceIndex] >= 0.0)
            {
                EventTime = ImpactTimes[SourceIndex];
                EventPosition = EvaluatePosition(SourceIndex, EventTime);
                bTriggered = true;
            }
            else if (Rule.Activation == EBarrageLayerActivation::OnProjectileDeath)
            {
                // A target proxy can estimate a Destroy-on-Hit death. It cannot
                // represent explicit destruction, Bounce/Pierce, or other actors.
                if (Source.CollisionMode == EBarrageCollisionMode::Destroy &&
                    ImpactTimes.IsValidIndex(SourceIndex) && ImpactTimes[SourceIndex] >= 0.0)
                {
                    EventTime = ImpactTimes[SourceIndex];
                    EventPosition = EvaluatePosition(SourceIndex, EventTime);
                    bTriggered = true;
                }
            }
            else if (Rule.Activation == EBarrageLayerActivation::OnProjectileExpired)
            {
                // A Destroy-on-Hit projectile cannot later expire. Avoid
                // manufacturing incompatible terminal outcomes in the preview.
                const bool bProxyDestroyed = Source.CollisionMode == EBarrageCollisionMode::Destroy &&
                    ImpactTimes.IsValidIndex(SourceIndex) && ImpactTimes[SourceIndex] >= 0.0;
                if (!bProxyDestroyed)
                {
                    EventTime = Source.FireTime + double(Source.Lifetime);
                    EventPosition = EvaluatePosition(SourceIndex, EventTime);
                    bTriggered = true;
                }
            }
            else if (Rule.Activation == EBarrageLayerActivation::AfterProjectileDistance)
            {
                if (Source.GravityMode == EBarrageGravityMode::ProviderAtSpawn ||
                    Source.GravityMode == EBarrageGravityMode::ProviderContinuous ||
                    (Source.StationaryReleaseAgeSeconds > 0.0f &&
                    (Source.ReleaseGravityMode == EBarrageGravityMode::ProviderAtSpawn ||
                     Source.ReleaseGravityMode == EBarrageGravityMode::ProviderContinuous)))
                {
                    bNeedsPIE = true;
                    continue;
                }
                const bool bProxyDestroyedBeforeExpiry = Source.CollisionMode == EBarrageCollisionMode::Destroy &&
                    ImpactTimes.IsValidIndex(SourceIndex) && ImpactTimes[SourceIndex] >= 0.0;
                const double UntilImpact = bProxyDestroyedBeforeExpiry
                    ? FMath::Max(0.0, ImpactTimes[SourceIndex] - Source.FireTime)
                    : double(Source.Lifetime);
                const double SampleAge = FMath::Min(FMath::Min(double(Source.Lifetime), UntilImpact),MaximumEventTravelSeconds);
                bDistanceApproximationCapped |= double(Source.Lifetime) > MaximumEventTravelSeconds;
                // Dense straight or curved shots with zero acceleration travel at
                // constant path speed. Solve their distance threshold in O(1)
                // rather than sampling up to 1,200 positions for EACH shot.
                // Quantize to a 60 Hz sample, consistent with the fallback and
                // the default fixed-step World simulation.
                const bool bRelease = Source.StationaryReleaseAgeSeconds > 0.0f;
                const EBarrageGravityMode EffectiveGravity = bRelease ? Source.ReleaseGravityMode : Source.GravityMode;
                const bool bZeroAcceleration = EffectiveGravity == EBarrageGravityMode::None ||
                    (EffectiveGravity == EBarrageGravityMode::Constant && Source.ConstantAcceleration.IsNearlyZero());
                const double Speed = bRelease ? double(Source.ReleaseSpeed) : double(Source.Speed);
                const double MovingStartAge = bRelease ? double(Source.StationaryReleaseAgeSeconds) : 0.0;
                const bool bSimplePath = !Source.bOrbit && !Source.bGroupOrbit && bZeroAcceleration && FMath::IsFinite(Speed);
                if (bSimplePath && Speed > UE_SMALL_NUMBER)
                {
                    const double RequiredAge = MovingStartAge + double(Rule.DistanceCm) / Speed;
                    if (RequiredAge <= SampleAge + 1.0e-8)
                    {
                        const double SampledAge = FMath::CeilToInt(RequiredAge / EventSampleStep - 1.0e-6) * EventSampleStep;
                        if (SampledAge <= SampleAge + 1.0e-8)
                        {
                            EventTime = Source.FireTime + SampledAge;
                            EventPosition = EvaluatePosition(SourceIndex, EventTime);
                            bTriggered = !EventPosition.ContainsNaN();
                        }
                    }
                }
                else if (!bSimplePath || Speed > UE_SMALL_NUMBER)
                {
                    // Orbit and gravity paths may change speed; measure the
                    // cumulative polyline distance, not just net displacement.
                    const int32 Steps = FMath::Max(1,FMath::CeilToInt(SampleAge/EventSampleStep));
                    FVector Previous = EvaluatePosition(SourceIndex,Source.FireTime);
                    double Traveled = 0.0;
                    for (int32 Step=1; Step<=Steps; ++Step)
                    {
                        const double Age = FMath::Min(SampleAge,Step*EventSampleStep);
                        const FVector Current = EvaluatePosition(SourceIndex,Source.FireTime+Age);
                        if (Current.ContainsNaN()) break;
                        Traveled += FVector::Distance(Previous,Current);
                        if (Traveled >= Rule.DistanceCm)
                        {
                            EventTime = Source.FireTime+Age;
                            EventPosition = Current;
                            bTriggered = true;
                            break;
                        }
                        Previous = Current;
                    }
                }
            }
            if (!bTriggered || EventPosition.ContainsNaN()) continue;
            FPreviewObservedEvent& Observed = ObservedEvents.AddDefaulted_GetRef();
            Observed.RuleIndex = RuleIndex;
            Observed.Time = EventTime;
            Observed.Position = EventPosition;
        }
        // Invocation-wide correlation keeps each rule's earliest observed event
        // across all source handles (within this compiler invocation only).
        for (const FPreviewObservedEvent& Event : ObservedEvents)
        {
            const FBarrageEventLayer& Rule = Playback.EventLayers[Event.RuleIndex];
            if (Rule.CorrelatedAllMask == 0 || Rule.CorrelationScope != EBarrageCorrelationScope::SourceInvocation) continue;
            auto& Gate = InvocationGateEvents.FindOrAdd(Rule.CorrelatedAllOrdinalRule);
            FInvocationPreviewEvent* Existing = Gate.Find(Event.RuleIndex);
            if (!Existing || Event.Time < Existing->Time)
            {
                FInvocationPreviewEvent Candidate;
                Candidate.RuleIndex = Event.RuleIndex;
                Candidate.Time = Event.Time;
                Candidate.Position = Event.Position;
                Gate.Add(Event.RuleIndex, Candidate);
            }
        }
        // The existing default ownership remains one stable projectile.
        // A completed gate emits once, from the final prerequisite's position.
        uint64 SeenRules = 0;
        for (const FPreviewObservedEvent& Event : ObservedEvents)
            SeenRules |= uint64(1) << Event.RuleIndex;
        TSet<int32> CompletedGates;
        for (const FPreviewObservedEvent& Event : ObservedEvents)
        {
            const FBarrageEventLayer& Rule = Playback.EventLayers[Event.RuleIndex];
            if (Rule.CorrelatedAllMask != 0 && Rule.CorrelationScope == EBarrageCorrelationScope::SourceInvocation) continue;
            int32 EmissionRuleIndex = Event.RuleIndex;
            double EventTime = Event.Time;
            FVector EventPosition = Event.Position;
            if (Rule.CorrelatedAllMask != 0)
            {
                const int32 GateId = Rule.CorrelatedAllOrdinalRule;
                if ((SeenRules & Rule.CorrelatedAllMask) != Rule.CorrelatedAllMask ||
                    CompletedGates.Contains(GateId)) continue;
                // The first rule timestamp is the beginning of this gate's
                // window, not the projectile's spawn time.
                double FirstTime = TNumericLimits<double>::Max();
                double LastTime = -TNumericLimits<double>::Max();
                for (const FPreviewObservedEvent& Candidate : ObservedEvents)
                    if ((Rule.CorrelatedAllMask & (uint64(1) << Candidate.RuleIndex)) != 0)
                    {
                        FirstTime = FMath::Min(FirstTime, Candidate.Time);
                        LastTime = FMath::Max(LastTime, Candidate.Time);
                    }
                CompletedGates.Add(GateId);
                if (Rule.MaxCorrelationWindowSeconds > 0.0f &&
                    LastTime - FirstTime > double(Rule.MaxCorrelationWindowSeconds) + 1.e-6) continue;
                // World emits from whichever prerequisite arrives last; tied
                // timestamps use rule order (the final rule wins).
                for (const FPreviewObservedEvent& Candidate : ObservedEvents)
                    if ((Rule.CorrelatedAllMask & (uint64(1) << Candidate.RuleIndex)) != 0 &&
                        (Candidate.Time > EventTime + 1.0e-9 ||
                         (FMath::IsNearlyEqual(Candidate.Time, EventTime, 1.0e-9) &&
                          Candidate.RuleIndex > EmissionRuleIndex)))
                    {
                        EmissionRuleIndex = Candidate.RuleIndex;
                        EventTime = Candidate.Time;
                        EventPosition = Candidate.Position;
                    }
            }
            const FBarrageEventLayer& EmissionRule = Playback.EventLayers[EmissionRuleIndex];
            const int32 CounterIndex = EmissionRule.CorrelatedAllOrdinalRule != INDEX_NONE
                ? EmissionRule.CorrelatedAllOrdinalRule : EmissionRuleIndex;
            const int32 Ordinal = PreviewEventOrdinals[CounterIndex]++;
            if (EmissionRule.EveryNth > 1 && Ordinal % EmissionRule.EveryNth != 0) continue;
            bEstimatedEvents = true;
            // Template anchor indices are local to the event's shot array.
            // Use local-to-global remapping, so nested Parent Then Formation
            // shots still resolve after the preview's final chronological sort.
            const int32 EventGroupIdentity = NextPreviewEventGroupIdentity--;
            TArray<int32> TemplateMap;
            TemplateMap.Reserve(EmissionRule.TemplateShots.Num());
            for (const FBarrageScheduledShot& Template : EmissionRule.TemplateShots)
            {
                if (Points.Num() >= MaxEmissions) { bTruncated = true; break; }
                const int32 Anchor = TemplateMap.IsValidIndex(Template.AnchorIndex)
                    ? TemplateMap[Template.AnchorIndex] : INDEX_NONE;
                const int32 Added = AddPoint(Template,
                    EventTime + double(EmissionRule.StartDelaySeconds) + Template.FireTime,
                    Anchor == INDEX_NONE ? EventPosition : Points[Anchor].Position, Anchor);
                if (Template.bGroupOrbit) Points[Added].GroupIdentity = EventGroupIdentity;
                TemplateMap.Add(Added);
            }
        }
        // At the frontier of this breadth-first expansion, finalize complete
        // invocation gates and append their children. The for loop then sees
        // those appended points, including any downstream event dependencies.
        if (SourceIndex == Points.Num() - 1)
        {
            for (auto& GatePair : InvocationGateEvents)
            {
                const int32 GateId = GatePair.Key;
                if (CompletedInvocationGates.Contains(GateId) || !Playback.EventLayers.IsValidIndex(GateId)) continue;
                const FBarrageEventLayer& GateRule = Playback.EventLayers[GateId];
                const auto& Events = GatePair.Value;
                uint64 SeenMask = 0;
                double FirstTime = TNumericLimits<double>::Max();
                double LastTime = -TNumericLimits<double>::Max();
                int32 FinalRuleIndex = INDEX_NONE;
                FVector FinalPosition = FVector::ZeroVector;
                for (const auto& CandidatePair : Events)
                {
                    const FInvocationPreviewEvent& Candidate = CandidatePair.Value;
                    SeenMask |= uint64(1) << Candidate.RuleIndex;
                    FirstTime = FMath::Min(FirstTime, Candidate.Time);
                    if (Candidate.Time > LastTime + 1.e-9 ||
                        (FMath::IsNearlyEqual(Candidate.Time, LastTime, 1.e-9) && Candidate.RuleIndex > FinalRuleIndex))
                    {
                        LastTime = Candidate.Time;
                        FinalRuleIndex = Candidate.RuleIndex;
                        FinalPosition = Candidate.Position;
                    }
                }
                if ((SeenMask & GateRule.CorrelatedAllMask) != GateRule.CorrelatedAllMask ||
                    FinalRuleIndex == INDEX_NONE) continue;
                CompletedInvocationGates.Add(GateId);
                if (GateRule.MaxCorrelationWindowSeconds > 0.0f &&
                    LastTime - FirstTime > double(GateRule.MaxCorrelationWindowSeconds) + 1.e-6) continue;
                const FBarrageEventLayer& Rule = Playback.EventLayers[FinalRuleIndex];
                const int32 Ordinal = PreviewEventOrdinals[GateId]++;
                if (Rule.EveryNth > 1 && Ordinal % Rule.EveryNth != 0) continue;
                bEstimatedEvents = true;
                const int32 EventGroupIdentity = NextPreviewEventGroupIdentity--;
                TArray<int32> TemplateMap;
                TemplateMap.Reserve(Rule.TemplateShots.Num());
                for (const FBarrageScheduledShot& Template : Rule.TemplateShots)
                {
                    if (Points.Num() >= MaxEmissions) { bTruncated = true; break; }
                    const int32 Anchor = TemplateMap.IsValidIndex(Template.AnchorIndex)
                        ? TemplateMap[Template.AnchorIndex] : INDEX_NONE;
                    const int32 Added = AddPoint(Template,
                        LastTime + double(Rule.StartDelaySeconds) + Template.FireTime,
                        Anchor == INDEX_NONE ? FinalPosition : Points[Anchor].Position, Anchor);
                    if (Template.bGroupOrbit) Points[Added].GroupIdentity = EventGroupIdentity;
                    TemplateMap.Add(Added);
                }
            }
        }
    }
    // Event chains arrive in dependency order, not necessarily time order.
    // CountThrough and shot-stepping require chronological order, and dynamic
    // anchor links must retain their identity through the permutation.
    if (bEstimatedEvents)
    {
        TArray<int32> Order;
        Order.Reserve(Points.Num());
        for (int32 I=0;I<Points.Num();++I) Order.Add(I);
        Order.Sort([this](int32 A,int32 B)
        {
            if (Points[A].FireTime != Points[B].FireTime) return Points[A].FireTime < Points[B].FireTime;
            return A<B;
        });
        TArray<int32> Remap;
        Remap.SetNum(Points.Num());
        TArray<FBarragePreviewPoint> Chronological;
        TArray<double> ChronologicalImpacts;
        Chronological.Reserve(Points.Num());
        ChronologicalImpacts.Reserve(Points.Num());
        for (int32 I=0;I<Order.Num();++I)
        {
            Remap[Order[I]]=I;
            Chronological.Add(MoveTemp(Points[Order[I]]));
            ChronologicalImpacts.Add(ImpactTimes[Order[I]]);
        }
        for (FBarragePreviewPoint& Point : Chronological)
            if (Point.bAnchored && Remap.IsValidIndex(Point.AnchorIndex))
                Point.AnchorIndex=Remap[Point.AnchorIndex];
        Points=MoveTemp(Chronological);
        ImpactTimes=MoveTemp(ChronologicalImpacts);
    }
    Duration = Points.IsEmpty() ? 0.0 : Points.Last().FireTime;
    FlightDuration = Duration;
    for (const FBarragePreviewPoint& P : Points)
    {
        // Capped preview keeps slider useful even for extremely long-lived bullets.
        if (FMath::IsFinite(P.Lifetime) && P.Lifetime > 0)
            FlightDuration = FMath::Max(FlightDuration, P.FireTime + FMath::Min(8.0, static_cast<double>(P.Lifetime)));
    }
    // Stable camera framing for the full authored volume. Dynamic recentering every
    // scrub frame makes a moving bullet appear stationary, so fit is compiled once.
    for (int32 I = 0; I < Points.Num(); ++I)
    {
        const FBarragePreviewPoint& P = Points[I];
        EmissionBounds += P.Position;
        EmissionBounds += P.Position + P.Direction * 110.0;
        FlightBounds += P.Position;
        const double FlightSpan = FMath::Min(8.0, FMath::Max(0.0, double(P.Lifetime)));
        for (int32 Sample = 0; Sample <= 8; ++Sample)
            FlightBounds += EvaluatePosition(I, P.FireTime + FlightSpan * (double(Sample) / 8.0));
    }
    if (Target.bEnabled)
    {
        FlightBounds += Target.PositionAt(0.0) + FVector(Target.CapsuleRadiusCm, 0, Target.CapsuleHalfHeightCm);
        FlightBounds += Target.PositionAt(0.0) - FVector(Target.CapsuleRadiusCm, 0, Target.CapsuleHalfHeightCm);
        for (int32 S = 0; S <= 12; ++S) FlightBounds += Target.PositionAt(FlightDuration * S / 12.0);
    }
    bValid = !Points.IsEmpty();
    bTruncated |= Points.Num() >= MaxEmissions;
    Message = FString::Printf(TEXT("%d preview shots%s%s%s%s%s%s%s%s"), Points.Num(),
        bTruncated ? TEXT(" (preview budget reached)") : TEXT(""),
        bAim ? (Target.bEnabled ? TEXT(" | capsule target (preview)") : TEXT(" | target preview at +X 500 cm")) : TEXT(""),
        bHasUnsupportedGravity ? TEXT(" | external gravity requires PIE") : TEXT(""),
        bEstimatedEvents ? (Target.bEnabled ? TEXT(" | preview event gates / target-proxy collision ESTIMATED") : TEXT(" | distance/expiration event gates estimated")) : TEXT(""),
        bNeedsPIE ? TEXT(" | impact/destruction or provider events require PIE") : TEXT(""),
        bDisabledCollisionPrerequisite ? TEXT(" | IMPACT SETUP: source collision is disabled") : TEXT(""),
        bDistanceApproximationCapped ? TEXT(" | distance preview capped at 20s per projectile") : TEXT(""),
        Target.bEnabled ? TEXT(" | capsule tests: first 512 collidable shots, 8s; approximate, not World collision") : TEXT(""));
    return bValid;
}

int32 FBarragePatternPreviewModel::CountTargetHitsThrough(double Seconds) const
{
    int32 Count = 0;
    for (double T : ImpactTimes) if (T >= 0.0 && T <= Seconds) ++Count;
    return Count;
}

int32 FBarragePatternPreviewModel::CountThrough(double TimeSeconds) const
{
    if (!FMath::IsFinite(TimeSeconds)) return 0;
    int32 Low = 0, High = Points.Num();
    while (Low < High)
    {
        const int32 Mid = Low + (High - Low) / 2;
        if (Points[Mid].FireTime <= TimeSeconds + 0.000001) Low = Mid + 1;
        else High = Mid;
    }
    return Low;
}

bool FBarragePatternPreviewModel::IsAliveAt(int32 Index, double GlobalTime) const
{
    if (!Points.IsValidIndex(Index) || GlobalTime < Points[Index].FireTime || GlobalTime-Points[Index].FireTime>=Points[Index].Lifetime) return false;
    // A Destroy-on-Hit proxy estimate also removes the preview marker/trail.
    // The actual hit remains World-only and is never reported as verified.
    if (Points[Index].CollisionMode == EBarrageCollisionMode::Destroy &&
        ImpactTimes.IsValidIndex(Index) && ImpactTimes[Index] >= 0.0 &&
        GlobalTime >= ImpactTimes[Index]) return false;
    // A scheduled age child is conditional on its parent still existing. The analytic
    // preview can at least rule out known lifetime expiry (actual collision is PIE-only).
    int32 Current=Index;
    for(int32 Depth=0;Depth<8;++Depth)
    {
        const FBarragePreviewPoint& P=Points[Current];
        if(!P.bAnchored) return true;
        if(!Points.IsValidIndex(P.AnchorIndex) || P.AnchorIndex==Current) return false;
        const FBarragePreviewPoint& Parent=Points[P.AnchorIndex];
        if(P.FireTime-Parent.FireTime>=Parent.Lifetime) return false;
        Current=P.AnchorIndex;
    }
    return !Points[Current].bAnchored;
}

FVector FBarragePatternPreviewModel::EvaluatePosition(int32 Index, double GlobalTime) const
{
    return EvaluatePositionInternal(Index, GlobalTime, 0);
}

FVector FBarragePatternPreviewModel::EvaluateFacing(int32 Index, double GlobalTime) const
{
    if (!Points.IsValidIndex(Index)) return FVector::ForwardVector;
    const FBarragePreviewPoint& P = Points[Index];
    const FVector Initial = P.Direction.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
    if (GlobalTime <= P.FireTime) return Initial;
    const double Age = FMath::Max(0.0, GlobalTime - P.FireTime);
    // A stationary Tracker does not produce a usable positional derivative.
    // Reconstruct the entrance orientation and integrate the turn-rate limit
    // using the same 60 Hz steering increment as the runtime.
    for (int32 PhaseIndex = 0; PhaseIndex < int32(P.MotionProgram.NumPhases); ++PhaseIndex)
    {
        const FBarrageMotionPhase& Phase = P.MotionProgram.Phases[PhaseIndex];
        if (!Phase.bStationary || !Phase.bTracker) continue;
        const double StartAge = PhaseIndex > 0 &&
            P.MotionProgram.Phases[PhaseIndex - 1].TransitionCondition == EBarrageMotionTransitionCondition::Age
                ? double(P.MotionProgram.Phases[PhaseIndex - 1].EndAgeSeconds) : 0.0;
        const double EndAge = PhaseIndex + 1 < int32(P.MotionProgram.NumPhases) &&
            Phase.TransitionCondition == EBarrageMotionTransitionCondition::Age
                ? double(Phase.EndAgeSeconds) : TNumericLimits<double>::Max();
        if (Age < StartAge || Age >= EndAge) continue;
        const double StartTime = P.FireTime + StartAge;
        const FVector StartPosition = EvaluatePosition(Index, StartTime);
        const FVector Previous = EvaluatePosition(Index, FMath::Max(P.FireTime, StartTime - 0.005));
        FVector Facing = (StartPosition - Previous).GetSafeNormal(UE_SMALL_NUMBER, Initial);
        // Stationary aiming with a static target is exactly one bounded turn.
        // Moving-target samples are capped to avoid frame spikes for thousands
        // of shots with long authored lifetimes.
        if (!Target.bEnabled)
        {
            if (P.bHasTrackerTarget)
                Facing = FBarrageSimulation::SteerToward(Facing, StartPosition, P.TrackerTargetPosition,
                    Phase.TrackerTurnRateDegrees, GlobalTime - StartTime).GetSafeNormal(UE_SMALL_NUMBER, Facing);
            return Facing;
        }
        const double SimEnd = GlobalTime;
        const double FixedSpan = FMath::Max(1.0 / 60.0, (SimEnd - StartTime) / 240.0);
        for (double Time = StartTime; Time < SimEnd - 1.e-9; )
        {
            const double Span = FMath::Min(FixedSpan, SimEnd - Time);
            const FVector Aim = Target.bEnabled ? Target.PositionAt(Time + Span) : P.TrackerTargetPosition;
            if (Target.bEnabled || P.bHasTrackerTarget)
                Facing = FBarrageSimulation::SteerToward(Facing, StartPosition, Aim,
                    Phase.TrackerTurnRateDegrees, Span).GetSafeNormal(UE_SMALL_NUMBER, Facing);
            Time += Span;
        }
        return Facing;
    }
    // For translating shots, the trajectory tangent conveys authored facing.
    const double Sample = 0.004;
    const FVector Current = EvaluatePosition(Index, GlobalTime);
    const FVector Earlier = EvaluatePosition(Index, FMath::Max(P.FireTime, GlobalTime - Sample));
    return (Current - Earlier).GetSafeNormal(UE_SMALL_NUMBER, Initial);
}

TArray<FBarragePreviewMotionEvent> FBarragePatternPreviewModel::EvaluateMotionEvents(int32 Index, double ThroughGlobalTime) const
{
    TArray<FBarragePreviewMotionEvent> Events;
    if (!Points.IsValidIndex(Index) || ThroughGlobalTime <= Points[Index].FireTime) return Events;
    EvaluatePositionInternal(Index, ThroughGlobalTime, 0, &Events);
    Events.Sort([](const FBarragePreviewMotionEvent& A, const FBarragePreviewMotionEvent& B)
    {
        if (A.Time != B.Time) return A.Time < B.Time;
        return A.FromPhase < B.FromPhase;
    });
    return Events;
}

FVector FBarragePatternPreviewModel::EvaluatePositionInternal(int32 Index, double GlobalTime, int32 Depth, TArray<FBarragePreviewMotionEvent>* TraceEvents) const
{
    if (!Points.IsValidIndex(Index)) return FVector::ZeroVector;
    const FBarragePreviewPoint& P = Points[Index];
    // Hard recursion limit protects preview from malformed parent indexes.
    FVector SpawnPosition = P.Position;
    if (P.bAnchored && Depth < 8 && Points.IsValidIndex(P.AnchorIndex) && P.AnchorIndex != Index)
        SpawnPosition = EvaluatePositionInternal(P.AnchorIndex, P.FireTime, Depth + 1) + P.RelativeAnchorOffset;
    const double Age = FMath::Max(0.0, GlobalTime - P.FireTime);
    // Re-formed groups use the same invocation-scoped center history. All
    // members evaluate that center by phase/clock, never by projectile order.
    auto SharedPhaseCenter = [&](const FBarrageMotionPhase& Phase, int32 PhaseIndex,
        double PhaseStart, double AtClock) -> FTrackedGroupFrame
    {
        FTrackedGroupFrame Initial;
        Initial.Center=P.OrbitCenter;
        Initial.Velocity=Phase.GroupTravelVelocity*Phase.SpeedMultiplier;
        const double Elapsed=FMath::Max(0.0,AtClock-PhaseStart);
        if (!Phase.bTracker || P.GroupIdentity == INDEX_NONE)
        {
            Initial.Center+=Initial.Velocity*Elapsed;
            return Initial;
        }
        constexpr double Fixed=1.0/60.0;
        constexpr int32 MaxFrames=7201;
        const int32 Key=P.GroupIdentity*32+PhaseIndex;
        TArray<FTrackedGroupFrame>& Frames=ReentryGroupPaths.FindOrAdd(Key);
        if (Frames.IsEmpty()) Frames.Add(Initial);
        const int32 FullSteps=FMath::Min(FMath::Max(0,FMath::FloorToInt(Elapsed/Fixed+1.e-8)),MaxFrames-1);
        auto Advance=[&](FTrackedGroupFrame From,double Clock,double Span)->FTrackedGroupFrame
        {
            if (P.bHasTrackerTarget)
            {
                const double WorldTime=P.FireTime-double(P.GroupClockOffsetSeconds)+Clock;
                FVector Aim=Target.bEnabled?Target.PositionAt(WorldTime):P.TrackerTargetPosition;
                if (Phase.bTrackerPredictLead && Target.bEnabled)
                    Aim=FBarrageSimulation::PredictInterceptTarget(From.Center,From.Velocity.Size(),
                        Aim,Target.VelocityAt(WorldTime),Phase.TrackerMaxLeadSeconds);
                From.Velocity=FBarrageSimulation::SteerToward(From.Velocity,From.Center,
                    Aim,Phase.TrackerTurnRateDegrees,Span);
            }
            From.Center+=From.Velocity*Span;
            return From;
        };
        while(Frames.Num()<=FullSteps)
        {
            const int32 Completed=Frames.Num()-1;
            Frames.Add(Advance(Frames.Last(),PhaseStart+Completed*Fixed,Fixed));
        }
        FTrackedGroupFrame Result=Frames[FullSteps];
        const double Remainder=FMath::Max(0.0,Elapsed-double(FullSteps)*Fixed);
        if(Remainder>1.e-9) Result=Advance(Result,PhaseStart+double(FullSteps)*Fixed,Remainder);
        return Result;
    };
    auto EvaluateIndependentPhases = [&](FVector Position, FVector Velocity, double Cursor, int32 FirstPhase, double InitialDistance = 0.0, double EndAgeOverride = -1.0) -> FVector
    {
        // The compiled interpreter owns ordinary Motion and the independent
        // portion of standalone Orbit. External provider gravity and impacts
        // remain deliberately PIE-only.
        const double EndMotionAge=EndAgeOverride>=0.0?EndAgeOverride:Age;
        const double MotionTimeOrigin=P.FireTime-double(P.GroupClockOffsetSeconds);
        double Traveled = InitialDistance;
        FVector Facing = P.Direction.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
        for (int32 PhaseIndex = FirstPhase; PhaseIndex < P.MotionProgram.NumPhases && Cursor < EndMotionAge - 1.e-9; ++PhaseIndex)
        {
            const FBarrageMotionPhase& Phase = P.MotionProgram.Phases[PhaseIndex];
            if (PhaseIndex > FirstPhase && !Phase.bStationary)
            {
                const FBarrageMotionPhase& Previous = P.MotionProgram.Phases[PhaseIndex - 1];
                if (Previous.ExitSpeedPolicy != EBarrageTransitionSpeedPolicy::PreserveVelocity)
                    Velocity = BarrageApplyExitSpeedPolicy(Previous.bStationary ? Facing : Velocity, Facing,
                        Previous.ExitSpeedPolicy, P.ReleaseSpeed, Previous.ExitCustomSpeedCmPerSecond) * Phase.SpeedMultiplier;
                else if (Previous.bStationary)
                    Velocity = Facing * P.ReleaseSpeed * Phase.SpeedMultiplier;
                else if (Velocity.IsNearlyZero())
                    Velocity = P.Direction * P.ReleaseSpeed * Phase.SpeedMultiplier;
                else Velocity *= Phase.SpeedMultiplier / Previous.SpeedMultiplier;
            }
            if (Phase.bStationary) Velocity = FVector::ZeroVector;
            const double PhaseStartAge = PhaseIndex>0 && P.MotionProgram.Phases[PhaseIndex-1].TransitionCondition==EBarrageMotionTransitionCondition::Age
                ? double(P.MotionProgram.Phases[PhaseIndex-1].EndAgeSeconds) : Cursor;
            const double GroupRate=FMath::DegreesToRadians(double(Phase.TurnRateDegrees));
            const FVector GroupAxis=P.OrbitAxis.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
            const FVector GroupEntryCenter=Phase.bGroupOrbit
                ? SharedPhaseCenter(Phase,PhaseIndex,PhaseStartAge,Cursor).Center : FVector::ZeroVector;
            const FVector GroupOffset=Phase.bGroupOrbit
                ? FQuat(GroupAxis,-GroupRate*FMath::Max(0.0,Cursor-PhaseStartAge)).RotateVector(Position-GroupEntryCenter)
                : FVector::ZeroVector;
            if(Phase.bGroupOrbit) Traveled=0.0; // group-scoped reference distance epoch
            // Re-enter an independent orbit at the exact current phase boundary.
            // This center is local to this phase, so repeated orbits never
            // accidentally reuse the original spawn anchor.
            const double OrbitRate = FMath::DegreesToRadians(double(Phase.TurnRateDegrees) * double(Phase.SpeedMultiplier));
            const FVector OrbitAxis = P.OrbitAxis.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
            FVector OrbitCenterVelocity = Phase.Mode == EBarrageMotionMode::PrescribedOrbit && Phase.bTracker
                ? Velocity * 0.5 : FVector::ZeroVector;
            FVector PhaseOrbitCenter = PhaseIndex == 0 && Phase.Mode == EBarrageMotionMode::PrescribedOrbit
                ? P.OrbitCenter
                : (Phase.Mode == EBarrageMotionMode::PrescribedOrbit && FMath::Abs(OrbitRate) > 1.e-9
                    ? Position - FVector::CrossProduct(Velocity - OrbitCenterVelocity, OrbitAxis) / OrbitRate : Position);
            if (Phase.Mode == EBarrageMotionMode::PrescribedOrbit && FMath::Abs(OrbitRate) <= 1.e-9)
                Velocity = FVector::ZeroVector;
            FVector Acceleration = FVector::ZeroVector;
            if (!Phase.bIgnoreGravity && !Phase.bStationary && Phase.Mode != EBarrageMotionMode::CurvedFlight)
            {
                if (P.ReleaseGravityMode == EBarrageGravityMode::Constant) Acceleration = P.ConstantAcceleration;
                else if (P.ReleaseGravityMode == EBarrageGravityMode::World) Acceleration = GetPreviewWorldGravity();
            }
            // Tracker is a *history-dependent* steering operation. Evaluating one
            // giant age-sized steering step produces a different trajectory at
            // every requested timeline position and can appear to teleport.
            // Reconstruct the trajectory with fixed substeps, sampling the target
            // at each substep boundary. Untargeted phases keep the analytic path.
            double PhaseEndAge = PhaseIndex + 1 < P.MotionProgram.NumPhases &&
                Phase.TransitionCondition != EBarrageMotionTransitionCondition::Distance
                ? FMath::Min(EndMotionAge, double(Phase.EndAgeSeconds)) : EndMotionAge;
            if (Phase.bGroupOrbit)
            {
                double ReleaseDelay=Phase.GroupReleaseSeconds>0.f?double(Phase.GroupReleaseSeconds):DBL_MAX;
                if(Phase.GroupReleaseRevolutions>0.f && !FMath::IsNearlyZero(Phase.TurnRateDegrees))
                    ReleaseDelay=FMath::Min(ReleaseDelay,360.0*double(Phase.GroupReleaseRevolutions)/
                        FMath::Abs(double(Phase.TurnRateDegrees)));
                if(ReleaseDelay<DBL_MAX) PhaseEndAge=FMath::Min(PhaseEndAge,PhaseStartAge+ReleaseDelay);
            }
            const bool bDistanceTransition = PhaseIndex + 1 < P.MotionProgram.NumPhases &&
                Phase.TransitionCondition == EBarrageMotionTransitionCondition::Distance && !Phase.bStationary;
            while (Cursor < PhaseEndAge - 1.e-9)
            {
                double Span = PhaseEndAge - Cursor;
                if (Phase.bTracker && P.bHasTrackerTarget)
                    Span = FMath::Min(Span, 1.0 / 60.0);
                if (bDistanceTransition)
                {
                    const double Required = double(Phase.EndDistanceCm) - Traveled;
                    if (Required <= 1.e-8) break;
                    auto Length = [&](double T) -> double
                    {
                        if (Phase.bGroupOrbit)
                            return double(P.GroupReferenceRadiusCm) * FMath::Abs(GroupRate) * T;
                        if (Phase.Mode == EBarrageMotionMode::PrescribedOrbit)
                            return FVector::CrossProduct(OrbitAxis, Position - PhaseOrbitCenter).Size() *
                                FMath::Abs(OrbitRate) * T;
                        if (Phase.Mode == EBarrageMotionMode::CurvedFlight)
                            return Velocity.Size() * T;
                        return FBarrageSimulation::IntegrateTravelDistance(Velocity, Acceleration, T);
                    };
                    if (Length(Span) >= Required)
                    {
                        double Low = 0.0, High = Span;
                        for (int32 Iter = 0; Iter < 32; ++Iter)
                        {
                            const double Mid = (Low + High) * 0.5;
                            if (Length(Mid) >= Required) High = Mid;
                            else Low = Mid;
                        }
                        Span = High;
                    }
                }
                if (Span <= 1.e-9) break;
                if (Phase.bStationary && Phase.bTracker && P.bHasTrackerTarget)
                {
                    // Match the runtime's independent facing state while the
                    // projectile has zero velocity. The last heading becomes the
                    // next phase's launch direction.
                    const double SampleTime = MotionTimeOrigin + Cursor + Span;
                    const FVector Aim = Target.bEnabled ? Target.PositionAt(SampleTime) : P.TrackerTargetPosition;
                    Facing = FBarrageSimulation::SteerToward(Facing, Position, Aim,
                        Phase.TrackerTurnRateDegrees, Span).GetSafeNormal(UE_SMALL_NUMBER, Facing);
                }
                if (Phase.bTracker && P.bHasTrackerTarget && !Phase.bStationary && !Phase.bGroupOrbit)
                {
                    const double SampleTime = MotionTimeOrigin + Cursor;
                    FVector AimPosition = Target.bEnabled ? Target.PositionAt(SampleTime) : P.TrackerTargetPosition;
                    if (Target.bEnabled && Phase.bTrackerPredictLead)
                        AimPosition = FBarrageSimulation::PredictInterceptTarget(Position, Velocity.Size(),
                            AimPosition, Target.VelocityAt(SampleTime), Phase.TrackerMaxLeadSeconds);
                    if (Phase.Mode == EBarrageMotionMode::PrescribedOrbit)
                        OrbitCenterVelocity = FBarrageSimulation::SteerToward(OrbitCenterVelocity,
                            PhaseOrbitCenter, AimPosition, Phase.TrackerTurnRateDegrees, Span);
                    else
                        Velocity = FBarrageSimulation::SteerToward(Velocity, Position, AimPosition,
                            Phase.TrackerTurnRateDegrees, Span);
                }
                const FVector BeforeVelocity = Velocity;
                const FVector BeforePosition = Position;
                const FVector BeforeOrbitCenter = PhaseOrbitCenter;
                if (Phase.bGroupOrbit)
                {
                    const double Current=Cursor+Span;
                    const FTrackedGroupFrame Center=SharedPhaseCenter(Phase,PhaseIndex,PhaseStartAge,Current);
                    const FVector Offset=FQuat(GroupAxis,GroupRate*FMath::Max(0.0,Current-PhaseStartAge)).RotateVector(GroupOffset);
                    Position=Center.Center+Offset;
                    Velocity=Center.Velocity+FVector::CrossProduct(GroupAxis,Offset)*GroupRate;
                }
                else if (Phase.Mode == EBarrageMotionMode::PrescribedOrbit && !Phase.bStationary)
                {
                    const FVector Relative = Position - PhaseOrbitCenter;
                    const FVector Rotated = FQuat(OrbitAxis, OrbitRate * Span).RotateVector(Relative);
                    if (Phase.bTracker) PhaseOrbitCenter += OrbitCenterVelocity * Span;
                    Position = PhaseOrbitCenter + Rotated;
                    Velocity = FVector::CrossProduct(OrbitAxis, Rotated) * OrbitRate +
                        (Phase.bTracker ? OrbitCenterVelocity : FVector::ZeroVector);
                }
                else if (Phase.Mode == EBarrageMotionMode::CurvedFlight && !Phase.bStationary)
                {
                    FVector NextVelocity;
                    Position += FBarrageSimulation::AdvanceCurvedFlight(Velocity, P.OrbitAxis,
                        Phase.TurnRateDegrees, Span, NextVelocity);
                    Velocity = NextVelocity;
                }
                else if (!Phase.bStationary)
                {
                    Position += Velocity * Span + Acceleration * (0.5 * Span * Span);
                    Velocity += Acceleration * Span;
                }
                if (P.MotionProgram.bTracksDistance)
                    Traveled += Phase.bStationary ? 0.0
                        : Phase.bGroupOrbit ? double(P.GroupReferenceRadiusCm)*FMath::Abs(GroupRate)*Span
                        : Phase.Mode == EBarrageMotionMode::PrescribedOrbit
                            ? FVector::CrossProduct(OrbitAxis, BeforePosition - BeforeOrbitCenter).Size() *
                                FMath::Abs(OrbitRate) * Span
                        : Phase.Mode == EBarrageMotionMode::CurvedFlight
                            ? BeforeVelocity.Size() * Span
                        : FBarrageSimulation::IntegrateTravelDistance(BeforeVelocity, Acceleration, Span);
                Cursor += Span;
                if (bDistanceTransition && Traveled >= double(Phase.EndDistanceCm) - 1.e-7)
                    break;
            }
            // Emit the transition only when this phase actually finished before
            // the requested evaluation horizon, including Distance and NextEmission.
            if (TraceEvents && PhaseIndex+1<P.MotionProgram.NumPhases && Cursor<EndMotionAge-1.e-8)
            {
                FBarragePreviewMotionEvent Event;
                Event.Time = MotionTimeOrigin + Cursor;
                Event.FromPhase = PhaseIndex;
                Event.ToPhase = PhaseIndex + 1;
                Event.Condition = Phase.TransitionCondition;
                TraceEvents->Add(Event);
            }
            if (Phase.bGroupOrbit && PhaseIndex+1==P.MotionProgram.NumPhases && Cursor<EndMotionAge-1.e-9)
                Position+=Velocity*(EndMotionAge-Cursor); // terminal Group Release continues free-flight
            if (PhaseIndex + 1 == P.MotionProgram.NumPhases && Cursor < PhaseEndAge - 1.e-9)
                break;
        }
        return Position;
    };
    if (P.bGroupOrbit)
    {
        const FVector Axis = P.OrbitAxis.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
        const double Rate = FMath::DegreesToRadians(double(P.GroupTurnRateDegrees));
        const double StartClock = double(P.GroupClockOffsetSeconds);
        // A released Group Orbit projectile can enter a second authored Motion
        // phase. Keep the analytic fast path for ordinary releases; reconstruct
        // only the Tracker segment at fixed substeps.
        auto EvaluateReleased = [&](FVector Position, FVector Velocity, double Seconds, double StartGlobalTime) -> FVector
        {
            if (Seconds<=0.0) return Position;
            const FBarrageMotionProgram& Program=P.MotionProgram;
            if (Program.NumPhases<2)
            {
                FVector Acceleration=FVector::ZeroVector;
                if(P.ReleaseGravityMode==EBarrageGravityMode::Constant) Acceleration=P.ConstantAcceleration;
                else if(P.ReleaseGravityMode==EBarrageGravityMode::World) Acceleration=GetPreviewWorldGravity();
                return Position+Velocity*Seconds+Acceleration*(0.5*Seconds*Seconds);
            }
            const double GroupStart=P.FireTime-double(P.GroupClockOffsetSeconds);
            const double Clock=StartGlobalTime-GroupStart;
            const double InitialDistance=Program.Phases[0].TransitionCondition==EBarrageMotionTransitionCondition::Distance
                ? double(Program.Phases[0].EndDistanceCm) : 0.0;
            if (!Program.Phases[1].bStationary)
                Velocity = BarrageApplyExitSpeedPolicy(Velocity, P.Direction,
                    Program.Phases[0].ExitSpeedPolicy, P.ReleaseSpeed,
                    Program.Phases[0].ExitCustomSpeedCmPerSecond) * Program.Phases[1].SpeedMultiplier;
            return EvaluateIndependentPhases(Position,Velocity,Clock,1,InitialDistance,Clock+Seconds);
        };
        if (P.GroupReleaseSeconds > 0.0f && StartClock >= double(P.GroupReleaseSeconds))
        {
            const FVector CurrentCenter = P.OrbitCenter + P.GroupTravelVelocity * StartClock;
            const FVector CurrentOffset = SpawnPosition - CurrentCenter;
            const FVector Velocity = P.GroupTravelVelocity +
                FVector::CrossProduct(Axis, CurrentOffset) * Rate;
            return EvaluateReleased(SpawnPosition, Velocity, Age, P.FireTime);
        }
        if (TraceEvents && P.MotionProgram.NumPhases > 1 && P.GroupReleaseSeconds > 0.0f)
        {
            const double Release = P.FireTime + double(P.GroupReleaseSeconds) - StartClock;
            if (Release >= P.FireTime && Release < GlobalTime - 1.e-8)
                TraceEvents->Add({Release, 0, 1, P.MotionProgram.Phases[0].TransitionCondition});
        }
        const FVector InitialOffset = FQuat(Axis, -Rate * StartClock).RotateVector(
            SpawnPosition - P.OrbitCenter - P.GroupTravelVelocity * StartClock);
        const double EndClock = StartClock + Age;
        const double AttachedClock = P.GroupReleaseSeconds > 0.0f
            ? FMath::Min(EndClock, double(P.GroupReleaseSeconds)) : EndClock;
        const FVector Offset = FQuat(Axis, Rate * AttachedClock).RotateVector(InitialOffset);
        FVector Center = P.OrbitCenter + P.GroupTravelVelocity * AttachedClock;
        FVector CenterVelocity = P.GroupTravelVelocity;
        if (P.MotionProgram.NumPhases > 0 && P.MotionProgram.Phases[0].bTracker)
        {
            // One deterministic center history per Group identity, independent of
            // member spawn order, offset and preview scrub direction. Fixed steps
            // are cached once per group instead of repeated for each projectile.
            const FBarrageMotionPhase& Tracker = P.MotionProgram.Phases[0];
            constexpr double FixedStep = 1.0 / 60.0;
            constexpr int32 MaxCachedFrames = 7201; // 120 seconds of exact steering
            const double TargetTimeOrigin = P.FireTime - StartClock;
            TArray<FTrackedGroupFrame>* Frames = P.GroupIdentity != INDEX_NONE
                ? &TrackedGroupPaths.FindOrAdd(P.GroupIdentity) : nullptr;
            TArray<FTrackedGroupFrame> LocalFrames;
            if (!Frames) Frames = &LocalFrames;
            if (Frames->IsEmpty())
            {
                FTrackedGroupFrame Initial;
                Initial.Center = P.OrbitCenter;
                Initial.Velocity = P.GroupTravelVelocity;
                Frames->Add(Initial);
            }
            const int32 RequestedFullSteps = FMath::Max(0, FMath::FloorToInt(AttachedClock / FixedStep + 1.e-8));
            const int32 FullSteps = FMath::Min(RequestedFullSteps, MaxCachedFrames - 1);
            auto AdvanceCenter = [&](const FTrackedGroupFrame& From, double Time, double Span)
            {
                FTrackedGroupFrame Next = From;
                if (P.bHasTrackerTarget)
                {
                    const double SampleTime = TargetTimeOrigin + Time;
                    FVector Desired = Target.bEnabled ? Target.PositionAt(SampleTime) : P.TrackerTargetPosition;
                    if (Target.bEnabled && Tracker.bTrackerPredictLead)
                        Desired = FBarrageSimulation::PredictInterceptTarget(Next.Center, Next.Velocity.Size(),
                            Desired, Target.VelocityAt(SampleTime), Tracker.TrackerMaxLeadSeconds);
                    Next.Velocity = FBarrageSimulation::SteerToward(Next.Velocity, Next.Center, Desired,
                        Tracker.TrackerTurnRateDegrees, Span);
                }
                Next.Center += Next.Velocity * Span;
                return Next;
            };
            while (Frames->Num() <= FullSteps)
            {
                const int32 Completed = Frames->Num() - 1;
                Frames->Add(AdvanceCenter(Frames->Last(), Completed * FixedStep, FixedStep));
            }
            const FTrackedGroupFrame Base = (*Frames)[FullSteps];
            const double Remainder = FMath::Max(0.0, AttachedClock - FullSteps * FixedStep);
            const FTrackedGroupFrame Sample = Remainder > 1.e-9
                ? (FullSteps < MaxCachedFrames - 1
                    ? AdvanceCenter(Base, FullSteps * FixedStep, Remainder)
                    : FTrackedGroupFrame{Base.Center + Base.Velocity * Remainder, Base.Velocity})
                : Base;
            Center = Sample.Center;
            CenterVelocity = Sample.Velocity;
        }
        const FVector Position = Center + Offset;
        const double FreeSeconds = EndClock - AttachedClock;
        return EvaluateReleased(Position, CenterVelocity + FVector::CrossProduct(Axis, Offset) * Rate,
            FreeSeconds, GlobalTime - FreeSeconds);
    }
    if (P.bOrbit && P.MotionProgram.NumPhases >= 2 &&
        P.MotionProgram.Phases[0].Mode == EBarrageMotionMode::PrescribedOrbit &&
        !P.MotionProgram.Phases[0].bTracker)
    {
        const FVector Axis = P.OrbitAxis.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
        const FBarrageMotionPhase& OrbitPhase = P.MotionProgram.Phases[0];
        const double Rate = FMath::DegreesToRadians(double(P.OrbitDegreesPerSecond));
        const FVector Center = P.bAnchored ? P.OrbitCenter + SpawnPosition - P.RelativeAnchorOffset : P.OrbitCenter;
        const double ArcSpeed = FVector::CrossProduct(Axis, SpawnPosition - Center).Size() * FMath::Abs(Rate);
        const double ReleaseAge = OrbitPhase.TransitionCondition == EBarrageMotionTransitionCondition::Distance
            ? (ArcSpeed > 1.e-9 ? double(OrbitPhase.EndDistanceCm) / ArcSpeed : DBL_MAX)
            : double(OrbitPhase.EndAgeSeconds);
        if (TraceEvents && FMath::IsFinite(ReleaseAge) && ReleaseAge >= 0.0 && ReleaseAge < Age - 1.e-8)
            TraceEvents->Add({P.FireTime + ReleaseAge, 0, 1, OrbitPhase.TransitionCondition});
        const double OrbitAge = FMath::Min(Age, ReleaseAge);
        const FVector Rotated = FQuat(Axis, Rate * OrbitAge).RotateVector(SpawnPosition - Center);
        const FVector Position = Center + Rotated;
        if (Age <= ReleaseAge) return Position;
        const FBarrageMotionPhase& Next = P.MotionProgram.Phases[1];
        const FVector Tangent = FVector::CrossProduct(Axis, Rotated) * Rate;
        const FVector Velocity = Next.bStationary ? FVector::ZeroVector :
            BarrageApplyExitSpeedPolicy(Tangent, P.Direction, OrbitPhase.ExitSpeedPolicy,
                P.ReleaseSpeed, OrbitPhase.ExitCustomSpeedCmPerSecond) * Next.SpeedMultiplier;
        return EvaluateIndependentPhases(Position, Velocity,
            ReleaseAge+double(P.GroupClockOffsetSeconds),1,ArcSpeed*ReleaseAge,
            Age+double(P.GroupClockOffsetSeconds));
    }
    if (P.MotionProgram.NumPhases > 0)
        return EvaluateIndependentPhases(SpawnPosition,
            P.Direction * P.ReleaseSpeed * P.MotionProgram.Phases[0].SpeedMultiplier,
            double(P.GroupClockOffsetSeconds), 0, 0.0, Age+double(P.GroupClockOffsetSeconds));
    if (P.MovementTransitionAgeSeconds > 0.0f && Age > P.MovementTransitionAgeSeconds)
    {
        // Analytic two-stage evaluation, using the same curved-flight primitive
        // as the runtime. Collision and external gravity remain PIE-only.
        const double Pre = P.MovementTransitionAgeSeconds;
        const double Post = Age - Pre;
        const FVector ProfileVelocity = P.Direction * P.ReleaseSpeed;
        FVector PhaseEnd = SpawnPosition;
        FVector VelocityAtTransition = P.Direction * P.Speed;
        if (P.bCurved)
            PhaseEnd += FBarrageSimulation::AdvanceCurvedFlight(VelocityAtTransition, P.OrbitAxis,
                P.OrbitDegreesPerSecond, Pre, VelocityAtTransition);
        else
        {
            FVector A = FVector::ZeroVector;
            if (P.GravityMode == EBarrageGravityMode::Constant) A = P.ConstantAcceleration;
            else if (P.GravityMode == EBarrageGravityMode::World) A = GetPreviewWorldGravity();
            PhaseEnd += VelocityAtTransition * Pre + A * (0.5 * Pre * Pre);
            VelocityAtTransition += A * Pre;
        }
        if (P.MovementTransitionTo == EBarrageTransitionMovement::Stationary)
            return PhaseEnd;
        if (VelocityAtTransition.IsNearlyZero()) VelocityAtTransition = ProfileVelocity;
        if (P.MovementTransitionTo == EBarrageTransitionMovement::Curved)
        {
            FVector FinalVelocity;
            return PhaseEnd + FBarrageSimulation::AdvanceCurvedFlight(VelocityAtTransition, P.OrbitAxis,
                P.TransitionTurnRateDegrees, Post, FinalVelocity);
        }
        FVector A = FVector::ZeroVector;
        if (P.ReleaseGravityMode == EBarrageGravityMode::Constant) A = P.ConstantAcceleration;
        else if (P.ReleaseGravityMode == EBarrageGravityMode::World) A = GetPreviewWorldGravity();
        return PhaseEnd + VelocityAtTransition * Post + A * (0.5 * Post * Post);
    }
    if (P.StationaryReleaseAgeSeconds > 0.0f)
    {
        if (Age <= P.StationaryReleaseAgeSeconds) return SpawnPosition;
        const double MovingAge = Age - P.StationaryReleaseAgeSeconds;
        FVector Accel = FVector::ZeroVector;
        if (P.ReleaseGravityMode == EBarrageGravityMode::Constant) Accel = P.ConstantAcceleration;
        else if (P.ReleaseGravityMode == EBarrageGravityMode::World) Accel = GetPreviewWorldGravity();
        return SpawnPosition + P.Direction * (double(P.ReleaseSpeed) * MovingAge) + Accel * (0.5 * MovingAge * MovingAge);
    }
    if (P.bCurved)
    {
        FVector FinalVelocity;
        return SpawnPosition+FBarrageSimulation::AdvanceCurvedFlight(P.Direction*P.Speed,P.OrbitAxis,P.OrbitDegreesPerSecond,Age,FinalVelocity);
    }
    if (P.bOrbit)
    {
        const double OrbitAge = P.OrbitReleaseSeconds > 0.0f ? FMath::Min(Age, double(P.OrbitReleaseSeconds)) : Age;
        const double Rate = FMath::DegreesToRadians(double(P.OrbitDegreesPerSecond));
        const FVector Center = P.bAnchored ? P.OrbitCenter + SpawnPosition - P.RelativeAnchorOffset : P.OrbitCenter;
        const FVector Offset = SpawnPosition - Center;
        const FVector Rotated = FQuat(P.OrbitAxis.GetSafeNormal(), Rate * OrbitAge).RotateVector(Offset);
        FVector Position = Center + Rotated;
        if (P.OrbitReleaseSeconds <= 0.0f || Age <= P.OrbitReleaseSeconds) return Position;
        const double FreeAge = Age - P.OrbitReleaseSeconds;
        const FVector Tangent = FVector::CrossProduct(P.OrbitAxis.GetSafeNormal(), Rotated) * Rate;
        FVector Accel = FVector::ZeroVector;
        if (P.GravityMode == EBarrageGravityMode::Constant) Accel = P.ConstantAcceleration;
        else if (P.GravityMode == EBarrageGravityMode::World) Accel = GetPreviewWorldGravity();
        return Position + Tangent * FreeAge + Accel * (0.5 * FreeAge * FreeAge);
    }
    FVector Accel = FVector::ZeroVector;
    if (P.GravityMode == EBarrageGravityMode::Constant) Accel = P.ConstantAcceleration;
    else if (P.GravityMode == EBarrageGravityMode::World) Accel = GetPreviewWorldGravity();
    return SpawnPosition + P.Direction * (double(P.Speed) * Age) + Accel * (0.5 * Age * Age);
}
