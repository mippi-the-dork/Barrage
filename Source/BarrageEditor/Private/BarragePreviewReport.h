#pragma once

#include "CoreMinimal.h"

class UBarragePattern;
class FBarragePatternPreviewModel;

struct FBarragePreviewReportResult
{
    bool bSuccess = false;
    FString Folder;
    FString Message;
    int32 Samples = 0;
    int64 Rows = 0;
};

/** Export the same deterministic editor preview model that drives the viewport. */
class FBarragePreviewReport
{
public:
    static FBarragePreviewReportResult Write(const UBarragePattern* Pattern, const FBarragePatternPreviewModel& Model,
        double DurationSeconds, bool bFlightView);
};
