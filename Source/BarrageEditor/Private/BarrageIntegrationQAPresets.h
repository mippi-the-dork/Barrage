#pragma once

#include "BarrageAssets.h"

/** Editor-only, self-contained multi-layer QA recipes. No new serialized asset types. */
namespace BarrageIntegrationQA
{
    constexpr int32 NumPresets = 8;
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
            TEXT("Concurrent Delayed Patterns (384 Shots)")};
        return Index >= 0 && Index < NumPresets ? Names[Index] : TEXT("Unknown");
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
        return Out;
    }
}
