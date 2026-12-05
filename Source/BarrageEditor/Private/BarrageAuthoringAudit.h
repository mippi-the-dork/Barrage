#pragma once

#include "BarrageAssets.h"

// Advisory only. This never changes serialized patterns or production compiler output.
// Deliberately limits mathematical claims to a single gravity-free straight Profile
// movement. For curved, tracked, multi-phase or external gravity cases it reports
// uncertainty instead of inventing an impossibility or promising a collision.
namespace BarrageAuthoringAudit
{
    enum class ESeverity : uint8 { Info, Warning };
    struct FFinding
    {
        ESeverity Severity = ESeverity::Info;
        int32 LayerIndex = INDEX_NONE;
        FString Code;
        FString Explanation;
    };

    inline const UBarrageProjectileProfile* EffectiveProfile(const UBarragePattern* Pattern, int32 LayerIndex)
    {
        if (!Pattern || !Pattern->Layers.IsValidIndex(LayerIndex)) return nullptr;
        const auto& Layer = Pattern->Layers[LayerIndex];
        return Layer.Projectile ? Layer.Projectile.Get() : Pattern->Projectile.Get();
    }

    inline bool StraightProfile(const FBarragePatternLayer& Layer)
    {
        int32 MovementCount = 0;
        for (const FBarrageMotionBlock& Block : Layer.MotionBlocks)
        {
            if (!Block.bEnabled) return false;
            if (Block.Kind != EBarrageMotionBlockKind::Movement ||
                Block.Movement != EBarrageMovementMode::Profile) return false;
            if (!FMath::IsNearlyEqual(Block.SpeedMultiplier, 1.0f)) return false;
            ++MovementCount;
        }
        return MovementCount == 1;
    }

    inline TArray<FFinding> Inspect(const UBarragePattern* Pattern)
    {
        TArray<FFinding> Findings;
        if (!Pattern) return Findings;
        auto Add = [&](int32 Index, ESeverity Severity, const TCHAR* Code, const FString& Explanation)
        {
            FFinding& F = Findings.AddDefaulted_GetRef();
            F.LayerIndex = Index; F.Severity = Severity; F.Code = Code; F.Explanation = Explanation;
        };
        for (int32 I=0; I<Pattern->Layers.Num(); ++I)
        {
            const FBarragePatternLayer& Layer = Pattern->Layers[I];
            if (!Layer.bEnabled) continue;
            // A finite runtime ALL window is not necessarily satisfiable with the
            // current effective source profile. For the unambiguous straight-line
            // Distance + Expiration recipe, compute actual event separation.
            // Never flag deliberately rejecting QA fixtures or make claims for
            // acceleration, group orbit, tracked or multi-phase movement.
            if (Layer.ActivationCombination == EBarrageActivationCombination::All &&
                Layer.CorrelationScope == EBarrageCorrelationScope::SameProjectile &&
                Layer.MaxCorrelationWindowSeconds > 0.0f &&
                !Layer.Name.Contains(TEXT("Reject"), ESearchCase::IgnoreCase))
            {
                const FBarrageActivationBlock* Distance = nullptr;
                const FBarrageActivationBlock* Expiration = nullptr;
                int32 ActiveTriggers = 0;
                for (const FBarrageActivationBlock& Block : Layer.ActivationBlocks)
                {
                    if (!Block.bEnabled || Block.Kind != EBarrageActivationBlockKind::Trigger) continue;
                    ++ActiveTriggers;
                    if (Block.Trigger == EBarrageLayerActivation::AfterProjectileDistance) Distance = &Block;
                    if (Block.Trigger == EBarrageLayerActivation::OnProjectileExpired) Expiration = &Block;
                }
                if (ActiveTriggers == 2 && Distance && Expiration &&
                    Distance->SourceLayerId == Expiration->SourceLayerId)
                {
                    const int32 SourceIndex = Pattern->Layers.IndexOfByPredicate([&](const FBarragePatternLayer& Source)
                    { return Source.LayerId == Distance->SourceLayerId; });
                    if (Pattern->Layers.IsValidIndex(SourceIndex))
                    {
                        const FBarragePatternLayer& Source = Pattern->Layers[SourceIndex];
                        const UBarrageProjectileProfile* Profile = EffectiveProfile(Pattern, SourceIndex);
                        if (Profile && Profile->GravityMode == EBarrageGravityMode::None &&
                            (Profile->CollisionMode == EBarrageCollisionMode::Disabled ||
                             Profile->CollisionMode == EBarrageCollisionMode::Destroy) &&
                            StraightProfile(Source) && FMath::IsFinite(Profile->Speed) &&
                            FMath::IsFinite(Profile->Lifetime) && Profile->Speed > UE_SMALL_NUMBER &&
                            Profile->Lifetime > 0.0f && Distance->DistanceCm > 0.0f)
                        {
                            const double DistanceTime = double(Distance->DistanceCm) / double(Profile->Speed);
                            const double Lifetime = double(Profile->Lifetime);
                            const double Separation = Lifetime - DistanceTime;
                            if (Separation >= 0.0 &&
                                Separation > double(Layer.MaxCorrelationWindowSeconds) + 1.e-4)
                                Add(I, ESeverity::Warning, TEXT("CORRELATION_WINDOW_TOO_SHORT"),
                                    FString::Printf(TEXT("'%s' cannot satisfy its %.2fs window with source '%s': Distance occurs at %.2fs and Expiration at %.2fs (%.2fs apart). Change the source profile, threshold, or window."),
                                        *Layer.Name, Layer.MaxCorrelationWindowSeconds, *Source.Name,
                                        DistanceTime, Lifetime, Separation));
                        }
                    }
                }
            }
            for (const FBarrageActivationBlock& Trigger : Layer.ActivationBlocks)
            {
                if (!Trigger.bEnabled || Trigger.Kind != EBarrageActivationBlockKind::Trigger ||
                    Trigger.Trigger == EBarrageLayerActivation::PatternStart) continue;
                const int32 SourceIndex = Pattern->Layers.IndexOfByPredicate([&](const FBarragePatternLayer& Source)
                { return Source.LayerId == Trigger.SourceLayerId; });
                if (SourceIndex == INDEX_NONE) continue; // production validator owns missing layer errors
                const FBarragePatternLayer& Source = Pattern->Layers[SourceIndex];
                const UBarrageProjectileProfile* Profile = EffectiveProfile(Pattern, SourceIndex);
                if (!Profile)
                {
                    Add(I, ESeverity::Warning, TEXT("MISSING_SOURCE_PROFILE"),
                        FString::Printf(TEXT("Layer %d source '%s' has no effective Projectile Profile."), SourceIndex, *Source.Name));
                    continue;
                }
                if (Trigger.Trigger == EBarrageLayerActivation::AfterProjectileDistance &&
                    Source.bEnabled && Profile->GravityMode == EBarrageGravityMode::None && StraightProfile(Source) &&
                    FMath::IsFinite(Profile->Speed) && FMath::IsFinite(Profile->Lifetime) &&
                    Profile->Speed >= 0 && Profile->Lifetime > 0)
                {
                    const double Available = double(Profile->Speed) * double(Profile->Lifetime);
                    const bool bExpectedNegative = Layer.Name.Contains(TEXT("Unreachable"), ESearchCase::IgnoreCase) ||
                        Layer.Name.Contains(TEXT("Never Reached"), ESearchCase::IgnoreCase);
                    // Equality at lifetime expiration is boundary-sensitive: do not claim
                    // a definitive event ordering there. A tolerance avoids float noise.
                    const bool bDefinitelyTooFar = double(Trigger.DistanceCm) > Available + 0.01;
                    const bool bDefinitelyReachable = double(Trigger.DistanceCm) < Available - 0.01;
                    if (bExpectedNegative && bDefinitelyReachable)
                        Add(I, ESeverity::Warning, TEXT("NEGATIVE_FIXTURE_REACHABLE"),
                            FString::Printf(TEXT("'%s' expects an unreachable threshold, but source '%s' can travel %.1f cm before expiry (requires %.1f cm). Use the intended short-life profile or increase the threshold."),
                                *Layer.Name, *Source.Name, Available, Trigger.DistanceCm));
                    else if (bExpectedNegative && !bDefinitelyTooFar)
                        Add(I, ESeverity::Warning, TEXT("NEGATIVE_FIXTURE_BOUNDARY"),
                            FString::Printf(TEXT("'%s' has a distance requirement near the %.1f cm lifetime boundary; event ordering is not a reliable negative fixture."), *Layer.Name, Available));
                    else if (!bExpectedNegative && bDefinitelyTooFar)
                        Add(I, ESeverity::Warning, TEXT("DISTANCE_UNREACHABLE"),
                            FString::Printf(TEXT("'%s' requires %.1f cm from '%s', but its straight Profile path reaches at most %.1f cm before expiry. This event cannot activate without changing the profile or motion."),
                                *Layer.Name, Trigger.DistanceCm, *Source.Name, Available));
                }
                if (Trigger.Trigger == EBarrageLayerActivation::OnProjectileImpact &&
                    Profile->CollisionMode == EBarrageCollisionMode::Disabled)
                    Add(I, ESeverity::Warning, TEXT("IMPACT_COLLISION_DISABLED"),
                        FString::Printf(TEXT("'%s' requires Impact from '%s', but its effective Projectile Profile has Collision Disabled."), *Layer.Name, *Source.Name));
                if (Trigger.Trigger == EBarrageLayerActivation::OnProjectileDeath &&
                    Layer.ActivationCombination == EBarrageActivationCombination::All &&
                    Layer.CorrelationScope == EBarrageCorrelationScope::SameProjectile)
                {
                    bool bNeedsImpact = false;
                    for (const auto& Other : Layer.ActivationBlocks)
                        bNeedsImpact |= Other.bEnabled && Other.Kind == EBarrageActivationBlockKind::Trigger &&
                            Other.Trigger == EBarrageLayerActivation::OnProjectileImpact;
                    if (bNeedsImpact && Profile->CollisionMode != EBarrageCollisionMode::Destroy)
                        Add(I, ESeverity::Warning, TEXT("IMPACT_DEATH_REQUIRES_DESTRUCTION"),
                            FString::Printf(TEXT("'%s' requires Impact AND Death from the same projectile. Collision mode is not Destroy, so the hit does not guarantee the Death prerequisite."), *Layer.Name));
                }
            }
        }
        return Findings;
    }
    inline TArray<FString> TimingEvidence(const UBarragePattern* Pattern)
    {
        TArray<FString> Results;
        if (!Pattern) return Results;
        for (int32 I=0; I<Pattern->Layers.Num(); ++I)
        {
            const FBarragePatternLayer& Layer = Pattern->Layers[I];
            if (!Layer.bEnabled || Layer.ActivationCombination != EBarrageActivationCombination::All ||
                Layer.CorrelationScope != EBarrageCorrelationScope::SameProjectile) continue;
            const FBarrageActivationBlock* Distance = nullptr;
            const FBarrageActivationBlock* Expiration = nullptr;
            int32 TriggerCount = 0;
            for (const FBarrageActivationBlock& Block : Layer.ActivationBlocks)
            {
                if (!Block.bEnabled || Block.Kind != EBarrageActivationBlockKind::Trigger) continue;
                ++TriggerCount;
                if (Block.Trigger == EBarrageLayerActivation::AfterProjectileDistance) Distance = &Block;
                if (Block.Trigger == EBarrageLayerActivation::OnProjectileExpired) Expiration = &Block;
            }
            if (TriggerCount != 2 || !Distance || !Expiration ||
                Distance->SourceLayerId != Expiration->SourceLayerId) continue;
            const int32 SourceIndex = Pattern->Layers.IndexOfByPredicate([&](const FBarragePatternLayer& Source)
            { return Source.LayerId == Distance->SourceLayerId; });
            if (!Pattern->Layers.IsValidIndex(SourceIndex)) continue;
            const FBarragePatternLayer& Source = Pattern->Layers[SourceIndex];
            const UBarrageProjectileProfile* Profile = EffectiveProfile(Pattern, SourceIndex);
            if (!Profile || !StraightProfile(Source) || Profile->GravityMode != EBarrageGravityMode::None ||
                (Profile->CollisionMode != EBarrageCollisionMode::Disabled &&
                 Profile->CollisionMode != EBarrageCollisionMode::Destroy) ||
                !FMath::IsFinite(Profile->Speed) || Profile->Speed <= UE_SMALL_NUMBER ||
                !FMath::IsFinite(Profile->Lifetime) || Profile->Lifetime <= 0.0f ||
                Distance->DistanceCm <= 0.0f) continue;
            const double First = double(Distance->DistanceCm) / double(Profile->Speed);
            const double Last = double(Profile->Lifetime);
            if (First > Last + 1.e-4)
            {
                Results.Add(FString::Printf(TEXT("Layer %d '%s': %.1f cm cannot be reached before %.2fs expiration."),
                    I, *Layer.Name, Distance->DistanceCm, Last));
                continue;
            }
            const double Delta = FMath::Max(0.0, Last-First);
            const bool bBounded = Layer.MaxCorrelationWindowSeconds > 0.0f;
            const bool bAccept = !bBounded || Delta <= double(Layer.MaxCorrelationWindowSeconds) + 1.e-4;
            const FString WindowLabel = bBounded
                ? FString::Printf(TEXT("%.2fs"), Layer.MaxCorrelationWindowSeconds)
                : TEXT("unlimited");
            Results.Add(FString::Printf(TEXT("Layer %d '%s': Distance at %.2fs; Expiration at %.2fs; separation %.2fs; window %s; predicted %s (straight Profile; assumes no collision before expiration)."),
                I, *Layer.Name, First, Last, Delta, *WindowLabel,
                bAccept ? TEXT("ACCEPT") : TEXT("REJECT")));
        }
        return Results;
    }

    inline FString Format(const FFinding& Finding)
    {
        return FString::Printf(TEXT("%s layer=%d code=%s: %s"),
            Finding.Severity == ESeverity::Warning ? TEXT("WARNING") : TEXT("INFO"),
            Finding.LayerIndex, *Finding.Code, *Finding.Explanation);
    }
}
