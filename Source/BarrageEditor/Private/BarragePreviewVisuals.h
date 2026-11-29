#pragma once
#include "CoreMinimal.h"
#include "BarragePatternPreviewModel.h"

// Pure helper shared by the Slate renderer and headless automation tests.
struct FBarragePreviewVisuals
{
    // A pure budget resolver also used by editor automation. Never limits preview
    // simulation or reporting; drawing is intentionally budgeted independently.
    static FIntPoint ResolveDrawBudgets(int32 ProjectileLimit, int32 TrailLimit)
    {
        const int32 Drawn = FMath::Clamp(ProjectileLimit, 1, 100000);
        return FIntPoint(Drawn, FMath::Clamp(TrailLimit, 0, Drawn));
    }
    // Adaptive grid: choose 1/2/5 increments such that world lines are legible.
    static double GridSpacingForPixels(double PixelsPer100Cm);
    static FString FormatDistance(double DistanceCm);
    static bool IsActive(const FBarragePreviewPoint& Point, double Time, bool bFlightView, float PulseSeconds);
    static FLinearColor ColorAt(const FBarragePreviewPoint& Point, double Time, bool bFlightView,
        float PulseSeconds);
};
