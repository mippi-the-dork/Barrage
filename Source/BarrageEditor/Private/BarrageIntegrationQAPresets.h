#pragma once

#include "BarrageAssets.h"

/** Editor-only, self-contained multi-layer QA recipes. No new serialized asset types. */
namespace BarrageIntegrationQA
{
    constexpr int32 NumPresets = 21;
    inline const TCHAR* Name(int32 Index)
    {
        static const TCHAR* Names[] = {
            TEXT("Completion Chain (3 Layers)"),
            TEXT("Projectile Age Fanout (3 Layers)"),
            TEXT("Distance Reaction (3 Layers)"),
            TEXT("Two Sources ALL Gate (3 Layers)"),
            TEXT("Impact Then Death (3 Layers)"),
            TEXT("Dense Scheduled Relay (896 Shots)"),
            TEXT("Dense Age Fanout (576 Shots)"),
            TEXT("Concurrent Delayed Patterns (384 Shots)"),
            TEXT("Short-Life Wave Churn (2048 Shots)"),
            TEXT("Short-Life Separated Peaks (3072 Shots)"),
            TEXT("Correlated Distance + Expiration (World)"),
            TEXT("Correlated Impact + Death (World)"),
            TEXT("Correlated Distance + Impact + Death (World)"),
            TEXT("Correlated Distance Never Reached (Negative)"),
            TEXT("Correlated Target Miss (Negative)"),
            TEXT("Correlated Every Second Completion (8 Parents)"),
            TEXT("Correlated Window 1.1s (Pass)"),
            TEXT("Correlated Window 0.8s (Reject)"),
            TEXT("Invocation Impact + Expiration (Pass)"),
            TEXT("Invocation Impact + Expiration 2s (Reject)"),
            TEXT("Same-Projectile Impact + Expiration (Negative)")};
        return Index >= 0 && Index < NumPresets ? Names[Index] : TEXT("Unknown");
    }
    inline const TCHAR* Description(int32 Index)
    {
        switch (Index)
        {
        case 8: return TEXT("2,048 scheduled shots in three overlapping waves. Best with a 1.5-second, non-colliding profile. Measures churn and retirement, not GPU time.");
        case 9: return TEXT("3,072 scheduled shots in three separated waves. Use a 1.5-second, non-colliding profile to bound peak live shots.");
        case 10: return TEXT("8 sources at 100 cm/s, 1.5-second lifetime, gravity None, collision Disabled. Distance 50cm AND expiry produces 16 children at 1.5s.");
        case 11: return TEXT("1 source, 6 children on same-projectile Impact AND Death. Source profile: 100 cm/s, 7s, gravity None, Collision Destroy. Stationary target at +Y 400cm. Preview is a proxy, World is authoritative.");
        case 12: return TEXT("1 source, 4 children on Distance 100cm AND Impact AND Death. Requires a 7-second, 100 cm/s Collision Destroy source, target at +Y 400cm. Preview collision requires World verification.");
        case 13: return TEXT("NEGATIVE: 8 sources must expire BEFORE reaching 500cm. Requires speed 100 cm/s, lifetime 1.5s, gravity None; with 7s lifetime this fixture is NOT negative. Expect ZERO children.");
        case 14: return TEXT("NEGATIVE: source aims +X and intentionally misses the stationary target at +Y 400cm. Use Collision Destroy, 100 cm/s, 7s. Expect ZERO children; World tests verify real collision.");
        case 15: return TEXT("8 sources, 50cm distance AND expiration, Every Nth 2, 2 children per completed gate. Use a 1.5-second, 100 cm/s, no-gravity profile. Expect 8 children.");
        case 16: return TEXT("FINITE WINDOW POSITIVE: 8 sources at 100 cm/s with 1.5s lifetime; Distance 50cm at 0.5s and expiry at 1.5s are 1.0s apart. Window 1.1s accepts; expect 16 children.");
        case 17: return TEXT("FINITE WINDOW NEGATIVE: identical 8 source event pairs 1.0s apart; 0.8s window rejects each gate. Use 100 cm/s, 1.5s lifetime, gravity None. Expect ZERO children.");
        case 18: return TEXT("INVOCATION SCOPE: two source projectiles split direction (+Y hit and -X miss). With 100 cm/s, 7s lifetime, Collision Destroy and stationary +Y target at 400cm, one hits and dies, the other expires. One shared gate spawns 4 children at 7s (Editor collision is proxy-only).");
        case 19: return TEXT("INVOCATION WINDOW NEGATIVE: same split hit/miss source as 18, but 2s window rejects events about 3.5s apart. Use 100 cm/s, 7s lifetime, Collision Destroy; expect zero children.");
        case 20: return TEXT("PROJECTILE SCOPE NEGATIVE: same split hit/miss source as 18, but same-projectile correlation forbids mixing the impact with another projectile's expiration. Expect zero children.");
        default: return TEXT("Adds editable, linked Barrage gameplay test layers. Profile requirements depend on the fixture; World collision needs a blocking World actor, not the Editor proxy.");
        }
    }
    inline FBarragePatternLayer Layer(const TCHAR* Name, int32 Count, EBarrageFormation Form)
    {
        FBarragePatternLayer L = UBarragePattern::CreateDefaultLayer(Name);
        L.Settings.Count = Count;
        L.Settings.Formation = Form;
        L.Settings.Radius = Form == EBarrageFormation::Ring ? 80.f : 0.f;
        L.FormationBlocks[0].Geometry = L.Settings;
        return L;
    }
    inline FBarrageActivationBlock Trigger(EBarrageLayerActivation Event, FGuid Source = FGuid(), float Distance = 100.f)
    {
        FBarrageActivationBlock B;
        B.BlockId = FGuid::NewGuid(); B.Kind = EBarrageActivationBlockKind::Trigger;
        B.Trigger = Event; B.SourceLayerId = Source; B.DistanceCm = Distance;
        return B;
    }
    inline FBarrageActivationBlock Delay(float Seconds)
    {
        FBarrageActivationBlock B;
        B.BlockId = FGuid::NewGuid(); B.Kind = EBarrageActivationBlockKind::Delay;
        B.DelaySeconds = Seconds;
        return B;
    }
    inline FBarrageEmissionBlock Emission(EBarrageEmissionBlockKind Kind, float Interval, int32 Count = 2)
    {
        FBarrageEmissionBlock B;
        B.BlockId = FGuid::NewGuid(); B.Kind = Kind;
        B.IntervalSeconds = Interval; B.RepeatCount = Count;
        return B;
    }
    inline TArray<FBarragePatternLayer> Create(int32 Index)
    {
        TArray<FBarragePatternLayer> Out;
        if (Index < 0 || Index >= NumPresets) return Out;
        if (Index == 0) // Completion of staggered source activates secondary; secondary start activates tertiary.
        {
            auto A = Layer(TEXT("QA69 A - Staggered Source"), 4, EBarrageFormation::Ring);
            A.EmissionBlocks.Add(Emission(EBarrageEmissionBlockKind::Stagger, .1f));
            auto B = Layer(TEXT("QA69 B - After Source Completes"), 2, EBarrageFormation::Point);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterLayerFinishesEmitting, A.LayerId), Delay(.25f)};
            auto C = Layer(TEXT("QA69 C - After B Starts"), 3, EBarrageFormation::Ring);
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterLayerStarts, B.LayerId), Delay(.2f)};
            Out = {A, B, C};
        }
        else if (Index == 1) // Age fanout anchored to each parent; second-order spawn activation.
        {
            auto A = Layer(TEXT("QA69 A - Three Parents"), 3, EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA69 B - Age 0.75 Fanout"), 2, EBarrageFormation::Point);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileAge, A.LayerId), Delay(.75f)};
            auto C = Layer(TEXT("QA69 C - Fanout Followup"), 1, EBarrageFormation::Point);
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterLayerStarts, B.LayerId), Delay(.2f)};
            Out = {A, B, C};
        }
        else if (Index == 2) // Event activation from cumulative path distance.
        {
            auto A = Layer(TEXT("QA69 A - Distance Source"), 1, EBarrageFormation::Point);
            auto B = Layer(TEXT("QA69 B - 150cm Burst"), 6, EBarrageFormation::Ring);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileDistance, A.LayerId, 150.f)};
            auto C = Layer(TEXT("QA69 C - Burst Followup"), 2, EBarrageFormation::Point);
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileDistance, B.LayerId, 50.f)};
            Out = {A, B, C};
        }
        else if (Index == 3) // AND gate must wait for both scheduled sources.
        {
            auto A = Layer(TEXT("QA69 A - Immediate"), 1, EBarrageFormation::Point);
            auto B = Layer(TEXT("QA69 B - Delayed 1s"), 1, EBarrageFormation::Point);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart), Delay(1.f)};
            auto C = Layer(TEXT("QA69 C - ALL Gate +0.25s"), 5, EBarrageFormation::Ring);
            C.ActivationCombination = EBarrageActivationCombination::All;
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterLayerStarts, A.LayerId),
                Trigger(EBarrageLayerActivation::AfterLayerStarts, B.LayerId), Delay(.25f)};
            Out = {A, B, C};
        }
        else if (Index == 4) // World-only impact/death chain; requires collision-enabled projectile profile.
        {
            auto A = Layer(TEXT("QA70 A - Target-Facing Impact Source"), 1, EBarrageFormation::Point);
            // A single projectile must travel along +Y toward the 400cm target.
            // The editor target is a proxy, not a blocking World actor.
            A.Settings.Direction = EBarrageDirectionMode::Uniform;
            A.Settings.DirectionAngleDegrees = 90.f;
            A.FormationBlocks[0].Geometry = A.Settings;
            auto B = Layer(TEXT("QA69 B - On Impact"), 6, EBarrageFormation::Ring);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::OnProjectileImpact, A.LayerId)};
            auto C = Layer(TEXT("QA69 C - On Source Death"), 4, EBarrageFormation::Ring);
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::OnProjectileDeath, A.LayerId)};
            Out = {A, B, C};
        }
        else if (Index == 5) // 896 simultaneous projectiles, scheduled across three layers.
        {
            auto A = Layer(TEXT("QA70 A - Dense 128"), 128, EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA70 B - Dense 256"), 256, EBarrageFormation::Ring);
            auto C = Layer(TEXT("QA70 C - Dense 512"), 512, EBarrageFormation::Ring);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart), Delay(.5f)};
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart), Delay(1.f)};
            Out = {A,B,C};
        }
        else if (Index == 6) // 64 independent age events spawn 8 children each.
        {
            auto A = Layer(TEXT("QA70 A - Fanout 64"),64,EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA70 B - Fanout 512"),8,EBarrageFormation::Ring);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileAge,A.LayerId),Delay(.5f)};
            Out = {A,B};
        }
        else if (Index == 7) // Independent simultaneous/delayed layer starts.
        {
            auto A = Layer(TEXT("QA70 A - Pattern 128"),128,EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA70 B - Pattern 128"),128,EBarrageFormation::Ring);
            auto C = Layer(TEXT("QA70 C - Pattern 128"),128,EBarrageFormation::Ring);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart),Delay(.25f)};
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart),Delay(.75f)};
            Out = {A,B,C};
        }
        else if (Index == 8) // 512 + 512 + 1024 within 1.5 seconds, stressing overlap and retirement.
        {
            auto A = Layer(TEXT("QA72 A - Churn 512"),512,EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA72 B - Churn 512"),512,EBarrageFormation::Ring);
            auto C = Layer(TEXT("QA72 C - Churn 1024"),1024,EBarrageFormation::Ring);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart),Delay(.75f)};
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart),Delay(1.5f)};
            Out = {A,B,C};
        }
        else if (Index == 12) // Three prerequisites, all from the same impact source.
        {
            auto A = Layer(TEXT("QA73 A - Three-Event Target-Facing Source"),1,EBarrageFormation::Point);
            A.Settings.Direction = EBarrageDirectionMode::Uniform;
            A.Settings.DirectionAngleDegrees = 90.f;
            A.FormationBlocks[0].Geometry = A.Settings;
            auto B = Layer(TEXT("QA73 B - Distance AND Impact AND Death (4)"),4,EBarrageFormation::Ring);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileDistance,A.LayerId,100.f),
                Trigger(EBarrageLayerActivation::OnProjectileImpact,A.LayerId),
                Trigger(EBarrageLayerActivation::OnProjectileDeath,A.LayerId)};
            Out = {A,B};
        }
        else if (Index == 11) // Same impact must destroy the source; unrelated hits cannot satisfy ALL.
        {
            auto A = Layer(TEXT("QA73 A - Target-Facing Source"),1,EBarrageFormation::Point);
            A.Settings.Direction = EBarrageDirectionMode::Uniform;
            A.Settings.DirectionAngleDegrees = 90.f;
            A.FormationBlocks[0].Geometry = A.Settings;
            auto B = Layer(TEXT("QA73 B - Impact AND Death (6)"),6,EBarrageFormation::Ring);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::OnProjectileImpact,A.LayerId),
                Trigger(EBarrageLayerActivation::OnProjectileDeath,A.LayerId)};
            Out = {A,B};
        }
        else if (Index == 10) // Same projectile must both travel and expire; a different projectile cannot complete its gate.
        {
            auto A = Layer(TEXT("QA73 A - Correlated Source (8)"),8,EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA73 B - On Distance AND Expiration (2 each)"),2,EBarrageFormation::Point);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileDistance,A.LayerId,50.f),
                Trigger(EBarrageLayerActivation::OnProjectileExpired,A.LayerId)};
            Out = {A,B};
        }
        else if (Index == 13) // Must not complete if lifetime ends before the distance threshold.
        {
            auto A = Layer(TEXT("QA74 A - Eight Sources (1.5s)"),8,EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA74 B - Unreachable 500cm AND Expiration"),2,EBarrageFormation::Point);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileDistance,A.LayerId,500.f),
                Trigger(EBarrageLayerActivation::OnProjectileExpired,A.LayerId)};
            Out = {A,B};
        }
        else if (Index == 14) // Target exists, but the projectile must never reach it.
        {
            auto A = Layer(TEXT("QA74 A - Deliberate Target Miss"),1,EBarrageFormation::Point);
            A.Settings.Direction = EBarrageDirectionMode::Uniform;
            A.Settings.DirectionAngleDegrees = 0.f; // +X, stationary target on +Y
            A.FormationBlocks[0].Geometry = A.Settings;
            auto B = Layer(TEXT("QA74 B - Unmet Impact AND Death"),6,EBarrageFormation::Ring);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::OnProjectileImpact,A.LayerId),
                Trigger(EBarrageLayerActivation::OnProjectileDeath,A.LayerId)};
            Out = {A,B};
        }
        else if (Index == 15) // Every second *complete* gate, not every individual prerequisite.
        {
            auto A = Layer(TEXT("QA74 A - Eight Sources"),8,EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA74 B - Every Second Distance AND Expiration"),2,EBarrageFormation::Point);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileDistance,A.LayerId,50.f),
                Trigger(EBarrageLayerActivation::OnProjectileExpired,A.LayerId)};
            FBarrageActivationBlock Filter;
            Filter.BlockId = FGuid::NewGuid(); Filter.Kind = EBarrageActivationBlockKind::Filter;
            Filter.EveryNth = 2;
            B.ActivationBlocks.Add(Filter);
            Out = {A,B};
        }
        else if (Index == 16 || Index == 17) // Time-bounded SAME projectile event conjunction.
        {
            auto A = Layer(TEXT("QA75 A - Window Source (8)"), 8, EBarrageFormation::Ring);
            auto B = Layer(Index == 16 ? TEXT("QA75 B - Window 1.1s Pass") : TEXT("QA75 B - Window 0.8s Reject"),
                2, EBarrageFormation::Point);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.MaxCorrelationWindowSeconds = Index == 16 ? 1.1f : 0.8f;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::AfterProjectileDistance, A.LayerId, 50.f),
                Trigger(EBarrageLayerActivation::OnProjectileExpired, A.LayerId)};
            Out = {A, B};
        }
        else if (Index >= 18 && Index <= 20) // Impact and expiration MUST come from different source projectiles.
        {
            auto A = Layer(TEXT("QA76 A - Split Hit and Miss (2)"), 2, EBarrageFormation::Point);
            A.Settings.Direction = EBarrageDirectionMode::Uniform;
            A.Settings.DirectionAngleDegrees = 90.f; // first points +Y at stationary target
            A.FormationBlocks[0].Geometry = A.Settings;
            FBarrageEmissionBlock Sweep=Emission(EBarrageEmissionBlockKind::DirectionSweep,0.f);
            Sweep.DirectionStepDegrees=90.f; // next heading turns to -X, misses target
            A.EmissionBlocks.Add(Sweep);
            auto B = Layer(Index==18 ? TEXT("QA76 B - Invocation Hit AND Expiry Pass") :
                Index==19 ? TEXT("QA76 B - Invocation Window Reject") :
                TEXT("QA76 B - Same Projectile Must Reject"), 4, EBarrageFormation::Ring);
            B.ActivationCombination = EBarrageActivationCombination::All;
            B.CorrelationScope = Index==20 ? EBarrageCorrelationScope::SameProjectile :
                EBarrageCorrelationScope::SourceInvocation;
            B.MaxCorrelationWindowSeconds = Index==19 ? 2.0f : 0.0f;
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::OnProjectileImpact,A.LayerId),
                Trigger(EBarrageLayerActivation::OnProjectileExpired,A.LayerId)};
            Out = {A,B};
        }
        else if (Index == 9) // Same total count, but peak should not exceed one wave for 1.5s lifetime.
        {
            auto A = Layer(TEXT("QA72 A - Peak 1024"),1024,EBarrageFormation::Ring);
            auto B = Layer(TEXT("QA72 B - Peak 1024"),1024,EBarrageFormation::Ring);
            auto C = Layer(TEXT("QA72 C - Peak 1024"),1024,EBarrageFormation::Ring);
            B.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart),Delay(1.5f)};
            C.ActivationBlocks = {Trigger(EBarrageLayerActivation::PatternStart),Delay(3.0f)};
            Out = {A,B,C};
        }
        return Out;
    }
}
