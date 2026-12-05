#pragma once
#include "CoreMinimal.h"

// Presentation-only helper. Never change the report evidence or gameplay events to
// shorten the viewport strip. Raw diagnostics remain available in the Details menu.
namespace BarragePreviewStatus
{
    inline FString Compact(int32 Emitted, int32 Total, int32 WarningCount,
        bool bHasTarget, int32 EstimatedTargetHits, bool bValid)
    {
        if (!bValid) return FString::Printf(TEXT("Preview invalid | %d QA warning(s)"), WarningCount);
        FString Result = FString::Printf(TEXT("%d / %d emitted | %d QA warning(s)"),
            Emitted, Total, WarningCount);
        if (bHasTarget)
            Result += FString::Printf(TEXT(" | %d target hits (estimated)"), EstimatedTargetHits);
        return Result;
    }

    inline FString Details(const FString& CompactStatus, const FString& RawPreview,
        const TArray<FString>& Findings, const TArray<FString>& TimingEvidence)
    {
        FString Result = CompactStatus + TEXT("\n\nPreview diagnostics\n") + RawPreview;
        Result += TEXT("\n\nAuthoring QA\n");
        if (Findings.IsEmpty()) Result += TEXT("No authoring warnings.");
        else for (const FString& Finding : Findings) Result += TEXT("\n") + Finding;
        Result += TEXT("\n\nCorrelation timing (straight-profile estimates)\n");
        if (TimingEvidence.IsEmpty()) Result += TEXT("No supported straight-profile correlation timing estimates.");
        else for (const FString& Evidence : TimingEvidence) Result += TEXT("\n") + Evidence;
        Result += TEXT("\n\nEditor preview is not an authoritative World collision or gameplay-event capture. Use Report to export the complete configuration and evidence.");
        return Result;
    }
}
