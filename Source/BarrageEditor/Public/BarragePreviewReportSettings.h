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
    // Native defaults are independent of the project's Game.ini overrides.
    // Tests must check these constants, not GetDefault<> which loads saved config.
    static constexpr int32 DefaultMaxPreviewDrawnProjectiles = 6144;
    static constexpr int32 DefaultMaxPreviewTrajectoryTrails = 1280;
    virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
    virtual FName GetSectionName() const override { return TEXT("Barrage"); }

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting", meta=(DisplayName="Enable Preview Report"))
    bool bEnablePreviewReport = true;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting", meta=(ClampMin="1", ClampMax="240", UIMin="15", UIMax="120", Units="Hz"))
    int32 ReportSampleRateHz = 60;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting")
    bool bIncludeExactEmissionEvents = true;

    /** Export only exact spawn and Motion transition events, without periodic timeline samples.
        Useful for high-density emission/transition QA and substantially smaller CSV files. */
    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting", meta=(DisplayName="Events Only (No Periodic Samples)"))
    bool bEventRowsOnly = false;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting")
    bool bGenerateSummary = true;

    UPROPERTY(Config, EditAnywhere, Category="Preview Reporting", meta=(ClampMin="100", ClampMax="5000000"))
    int32 MaxReportRows = 500000;

    /** Maximum number of projectile markers and direction rays drawn by the Pattern Editor preview.
        Does not cap simulated projectiles, preview model data or report exports. */
    UPROPERTY(Config, EditAnywhere, Category="Preview Visualization", meta=(DisplayName="Maximum Drawn Projectiles", ClampMin="1", ClampMax="100000", UIMin="256", UIMax="16384"))
    int32 MaxPreviewDrawnProjectiles = DefaultMaxPreviewDrawnProjectiles;

    /** Maximum number of recent trajectory trails drawn in Travel mode.
        Effective count is also limited by Maximum Drawn Projectiles. */
    UPROPERTY(Config, EditAnywhere, Category="Preview Visualization", meta=(DisplayName="Maximum Trajectory Trails", ClampMin="0", ClampMax="100000", UIMin="0", UIMax="8192"))
    int32 MaxPreviewTrajectoryTrails = DefaultMaxPreviewTrajectoryTrails;
};
