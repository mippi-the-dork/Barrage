#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "BarragePreviewReportSettings.generated.h"

/** Editor-only settings for diagnostic exports. Never modifies cooked Barrage assets. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Barrage"))
class UBarragePreviewReportSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
    virtual FName GetSectionName() const override { return TEXT("Barrage"); }

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting", meta=(DisplayName="Enable Preview Report"))
    bool bEnablePreviewReport = true;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting", meta=(ClampMin="1", ClampMax="240", UIMin="15", UIMax="120", Units="Hz"))
    int32 ReportSampleRateHz = 60;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting")
    bool bIncludeExactEmissionEvents = true;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting")
    bool bGenerateSummary = true;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting", meta=(ClampMin="100", ClampMax="5000000"))
    int32 MaxReportRows = 500000;
};
