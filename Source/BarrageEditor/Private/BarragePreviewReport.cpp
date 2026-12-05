#include "BarragePreviewReport.h"
#include "BarragePreviewReportSettings.h"
#include "BarrageAuthoringAudit.h"
#include "BarragePatternPreviewModel.h"
#include "BarrageAssets.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Containers/StringConv.h"
#include "Serialization/Archive.h"
#include "UObject/UnrealType.h"

namespace
{
    FString Number(double V) { return FString::Printf(TEXT("%.6f"), V); }
    FString Vector(FVector V)
    {
        return Number(V.X) + TEXT(",") + Number(V.Y) + TEXT(",") + Number(V.Z);
    }
    void DescribeStruct(FString& Out, const UStruct* Type, const void* Data, const FString& Prefix, int32 Depth)
    {
        if (!Type || !Data || Depth > 10) return;
        for (TFieldIterator<FProperty> It(Type); It; ++It)
        {
            const FProperty* P = *It;
            const void* Value = P->ContainerPtrToValuePtr<void>(Data);
            const FString Name = Prefix + P->GetName();
            if (const FArrayProperty* Array = CastField<FArrayProperty>(P))
            {
                FScriptArrayHelper Helper(Array, Value);
                Out += FString::Printf(TEXT("%s.Count = %d\n"), *Name, Helper.Num());
                for (int32 Index=0; Index<Helper.Num(); ++Index)
                {
                    const void* Item = Helper.GetRawPtr(Index);
                    const FString ItemName = FString::Printf(TEXT("%s[%d]"), *Name, Index);
                    if (const FStructProperty* Nested = CastField<FStructProperty>(Array->Inner))
                    {
                        DescribeStruct(Out, Nested->Struct, Item, ItemName + TEXT("."), Depth + 1);
                    }
                    else
                    {
                        FString TextValue;
                        Array->Inner->ExportTextItem_Direct(TextValue, Item, nullptr, nullptr, PPF_None);
                        Out += ItemName + TEXT(" = ") + TextValue + TEXT("\n");
                    }
                }
            }
            else if (const FStructProperty* Nested = CastField<FStructProperty>(P))
            {
                DescribeStruct(Out, Nested->Struct, Value, Name + TEXT("."), Depth + 1);
            }
            else
            {
                FString TextValue;
                P->ExportTextItem_Direct(TextValue, Value, nullptr, nullptr, PPF_None);
                Out += Name + TEXT(" = ") + TextValue + TEXT("\n");
            }
        }
    }
    bool Save(const FString& Path, const FString& Content)
    {
        return FFileHelper::SaveStringToFile(Content, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    }
}

FBarragePreviewReportResult FBarragePreviewReport::Write(const UBarragePattern* Pattern,
    const FBarragePatternPreviewModel& Model, double DurationSeconds, bool bFlightView)
{
    FBarragePreviewReportResult Result;
    if (!Pattern || !Model.IsValid() || !FMath::IsFinite(DurationSeconds) || DurationSeconds <= 0.0)
    {
        Result.Message = TEXT("Pattern preview must be valid and have a positive duration.");
        return Result;
    }
    const UBarragePreviewReportSettings* Settings = GetDefault<UBarragePreviewReportSettings>();
    const int32 Rate = FMath::Clamp(Settings->ReportSampleRateHz, 1, 240);
    const int64 Limit = FMath::Clamp<int64>(Settings->MaxReportRows, 100, 5000000);
    const TArray<FBarragePreviewPoint>& Points = Model.GetPoints();
    if (Points.Num() > Limit)
    {
        Result.Message = FString::Printf(TEXT("%d projectiles exceed the maximum %lld report rows. Reduce the pattern or increase the configured limit."), Points.Num(), Limit);
        return Result;
    }
    const int64 TimeSteps = FMath::Clamp<int64>(static_cast<int64>(FMath::CeilToDouble(DurationSeconds * Rate)),1,10000000);
    TArray<TArray<FBarragePreviewMotionEvent>> MotionEvents;
    MotionEvents.SetNum(Points.Num());
    int64 KnownTransitions = 0;
    for (int32 I=0; I<Points.Num(); ++I)
    {
        const FBarragePreviewPoint& Point = Points[I];
        const double Through = FMath::Min(DurationSeconds, Point.FireTime + double(Point.Lifetime) - 1.e-6);
        MotionEvents[I] = Model.EvaluateMotionEvents(I, Through);
        KnownTransitions += MotionEvents[I].Num();
    }
    const int64 ReservedEvents = (Settings->bIncludeExactEmissionEvents ? Points.Num() : 0) + KnownTransitions;
    if (ReservedEvents >= Limit)
    {
        Result.Message = TEXT("Emission and known transition events exceed the row budget. Raise Max Report Rows or reduce projectile count.");
        return Result;
    }
    // Budget against each projectile's actual lifespan rather than assuming every shot
    // occupies the entire requested report duration. A 1.5s stress profile should not
    // trigger coarse sampling just because the pattern has many staggered emissions.
    // Count possible grid rows conservatively, so World-proxy early deaths can only
    // lower actual rows. The exact-event reservation is independent of this budget.
    auto MaximumGridRows = [&](int64 CandidateStride) -> int64
    {
        int64 Count = 0;
        for (const FBarragePreviewPoint& P : Points)
        {
            const double End = FMath::Min(DurationSeconds, P.FireTime + double(P.Lifetime));
            const int64 BeginStep = FMath::Max<int64>(0, FMath::CeilToDouble(P.FireTime * Rate - 1.e-7));
            const int64 EndStep = FMath::Min<int64>(TimeSteps,
                static_cast<int64>(FMath::FloorToDouble((End - 1.e-7) * Rate)));
            if (EndStep >= BeginStep)
            {
                const int64 BeginMultiple = FMath::DivideAndRoundUp(BeginStep, CandidateStride);
                const int64 EndMultiple = EndStep / CandidateStride;
                if (EndMultiple >= BeginMultiple) Count += EndMultiple - BeginMultiple + 1;
            }
            // The last partial-time grid point is clamped to DurationSeconds.
            if (TimeSteps % CandidateStride == 0 && DurationSeconds < double(TimeSteps) / Rate &&
                P.FireTime <= DurationSeconds && End > DurationSeconds)
                ++Count;
        }
        return Count;
    };
    int64 Stride = Settings->bEventRowsOnly ? TimeSteps + 1 : 1;
    if (!Settings->bEventRowsOnly)
    {
        // Most use cases fit at full resolution. Only scan additional strides if
        // the configured budget actually requires downsampling.
        while (Stride <= TimeSteps + 1 && MaximumGridRows(Stride) + ReservedEvents > Limit)
            ++Stride;
    }
    if (Stride > TimeSteps + 1)
    {
        Result.Message = TEXT("Report row limit is too small for projectile samples and exact events.");
        return Result;
    }
    const FString Id = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S")) + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
    const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Barrage"), TEXT("Reports"),
        FPaths::MakeValidFileName(Pattern->GetName() + TEXT("_") + Id));
    if (!IFileManager::Get().MakeDirectory(*Folder, true))
    {
        Result.Message = TEXT("Could not create report output directory: ") + Folder;
        return Result;
    }
    Result.Folder = Folder;
    FString CsvText = TEXT("report_id,time_s,sample_kind,projectile_id,layer_index,anchor_index,group_id,age_s,alive,phase_index,phase_mode,position_x_cm,position_y_cm,position_z_cm,velocity_x_cm_s,velocity_y_cm_s,velocity_z_cm_s,speed_cm_s,facing_x,facing_y,facing_z,path_distance_cm,orbit_center_x_cm,orbit_center_y_cm,orbit_center_z_cm,orbit_axis_x,orbit_axis_y,orbit_axis_z,orbit_turn_deg_s,group_velocity_x_cm_s,group_velocity_y_cm_s,group_velocity_z_cm_s,profile_speed_cm_s,fire_time_s,lifetime_s,impact_time_s,exit_speed_policy,boundary_speed_before_cm_s,boundary_speed_after_cm_s\n");
    // Open once and flush UTF-8 chunks to disk. Large dense reports no longer
    // allocate a multi-million-row FString before any of it can be written.
    const FString CsvPath = FPaths::Combine(Folder, TEXT("ProjectileTimeline.csv"));
    TUniquePtr<FArchive> CsvWriter(IFileManager::Get().CreateFileWriter(*CsvPath));
    if (!CsvWriter)
    {
        Result.Message = TEXT("Could not open CSV for writing: ") + CsvPath;
        return Result;
    }
    bool bCsvWriteFailed = false;
    auto FlushCsv = [&]()
    {
        if (CsvText.IsEmpty() || bCsvWriteFailed) return;
        FTCHARToUTF8 Encoded(*CsvText);
        CsvWriter->Serialize(const_cast<ANSICHAR*>(Encoded.Get()), Encoded.Length());
        bCsvWriteFailed = CsvWriter->IsError();
        CsvText.Reset();
    };
    FlushCsv();
    int64 Rows = 0;
    int64 PeakActive = 0;
    double MaximumSpeed = 0.0;
    int64 Spawned = 0;
    TArray<double> LastSample;
    LastSample.Init(-1.0, Points.Num());
    TArray<FVector> LastPosition;
    TArray<double> Traveled;
    LastPosition.SetNum(Points.Num());
    Traveled.Init(0.0, Points.Num());
    auto AddSample = [&](int32 Index, double Time, const TCHAR* Kind, int32 FromPhase = INDEX_NONE)
    {
        if (Rows >= Limit || !Model.IsAliveAt(Index,Time)) return;
        const FBarragePreviewPoint& P = Points[Index];
        const FVector Position = Model.EvaluatePosition(Index,Time);
        const FVector Facing = Model.EvaluateFacing(Index,Time).GetSafeNormal();
        const double Step = FMath::Max(1.0/120.0, 1.0/double(Rate));
        const double BackTime = FMath::Max(P.FireTime, Time-Step);
        const FVector Before = Model.EvaluatePosition(Index,BackTime);
        const FVector Velocity = Time>BackTime ? (Position-Before)/(Time-BackTime) : P.Direction.GetSafeNormal()*P.Speed;
        const bool bExactSpawn = FCString::Strcmp(Kind,TEXT("spawn"))==0;
        const bool bMotionTransition = FCString::Strcmp(Kind,TEXT("age_transition"))==0 ||
            FCString::Strcmp(Kind,TEXT("distance_transition"))==0 ||
            FCString::Strcmp(Kind,TEXT("next_emission_transition"))==0;
        const bool bExactEvent = bExactSpawn || bMotionTransition;
        // These one-sided derivatives do not straddle the transition boundary.
        // They remain ESTIMATES of preview motion, not authoritative runtime velocities.
        const double Probe = 1.0 / 1000.0;
        double BeforeSpeed = -1.0, AfterSpeed = -1.0;
        if (bMotionTransition && Time-Probe >= P.FireTime)
            BeforeSpeed = (Model.EvaluatePosition(Index,Time) -
                Model.EvaluatePosition(Index,Time-Probe)).Size()/Probe;
        if (bMotionTransition && Time+Probe < P.FireTime+P.Lifetime)
            AfterSpeed = (Model.EvaluatePosition(Index,Time+Probe) -
                Model.EvaluatePosition(Index,Time)).Size()/Probe;
        if (!bExactEvent)
        {
            if (LastSample[Index]>=0.0 && Time>LastSample[Index]) Traveled[Index]+=(Position-LastPosition[Index]).Size();
            LastPosition[Index]=Position;
            LastSample[Index]=Time;
        }
        int32 PhaseIndex = 0;
        bool bPhaseKnown = true;
        const double Age = Time-P.FireTime;
        for (int32 Phase=0; Phase+1<P.MotionProgram.NumPhases; ++Phase)
        {
            const FBarrageMotionPhase& Current = P.MotionProgram.Phases[Phase];
            if (Current.TransitionCondition != EBarrageMotionTransitionCondition::Age)
            {
                bPhaseKnown=false; break; // Do not invent a phase for distance/event-driven transitions.
            }
            if (Age+1.e-8>=Current.EndAgeSeconds) ++PhaseIndex;
            else break;
        }
        if (bMotionTransition && FromPhase >= 0 && FromPhase+1 < P.MotionProgram.NumPhases)
        {
            PhaseIndex = FromPhase + 1;
            bPhaseKnown = true;
        }
        if (P.MotionProgram.NumPhases==0) bPhaseKnown=false;
        FString PhaseName = TEXT("unknown");
        if (bPhaseKnown)
        {
            const FBarrageMotionPhase& Active = P.MotionProgram.Phases[PhaseIndex];
            if (Active.bStationary) PhaseName = TEXT("Stationary");
            else if (Active.bGroupOrbit) PhaseName = TEXT("GroupOrbit");
            else if (const UEnum* MotionEnum = StaticEnum<EBarrageMotionMode>())
                PhaseName = MotionEnum->GetNameStringByValue(int64(Active.Mode));
        }
        MaximumSpeed = FMath::Max(MaximumSpeed,Velocity.Size());
        FString ExitPolicy = TEXT("n/a");
        if (bMotionTransition && bPhaseKnown && PhaseIndex > 0)
        {
            const FBarrageMotionPhase& Exited = P.MotionProgram.Phases[PhaseIndex-1];
            if (const UEnum* PolicyEnum = StaticEnum<EBarrageTransitionSpeedPolicy>())
                ExitPolicy = PolicyEnum->GetNameStringByValue(int64(Exited.ExitSpeedPolicy));
        }
        CsvText += Id + TEXT(",") + Number(Time) + TEXT(",") + Kind + TEXT(",")
            + FString::FromInt(Index) + TEXT(",") + FString::FromInt(P.LayerIndex) + TEXT(",")
            + FString::FromInt(P.AnchorIndex) + TEXT(",") + FString::FromInt(P.GroupIdentity) + TEXT(",")
            + Number(Time-P.FireTime) + TEXT(",1,") + (bPhaseKnown ? FString::FromInt(PhaseIndex) : TEXT("-1"))
            + TEXT(",") + PhaseName + TEXT(",") + Vector(Position) + TEXT(",")
            + Vector(Velocity) + TEXT(",") + Number(Velocity.Size()) + TEXT(",")
            + Vector(Facing) + TEXT(",") + Number(bExactSpawn?0.0:Traveled[Index]) + TEXT(",")
            + Vector(P.OrbitCenter) + TEXT(",") + Vector(P.OrbitAxis) + TEXT(",")
            + Number(P.OrbitDegreesPerSecond) + TEXT(",") + Vector(P.GroupTravelVelocity)
            + TEXT(",") + Number(P.Speed) + TEXT(",") + Number(P.FireTime) + TEXT(",")
            + Number(P.Lifetime) + TEXT(",") + Number(Model.GetImpactTime(Index)) + TEXT(",")
            + ExitPolicy + TEXT(",") + Number(BeforeSpeed) + TEXT(",") + Number(AfterSpeed) + TEXT("\n");
        ++Rows;
        if (CsvText.Len() >= 65536) FlushCsv();
    };
    // Merge exact authored events with the fixed sampling grid in chronological order.
    // These event rows never mutate the sampled-distance accumulator.
    struct FReportEvent { double Time; int32 Index; bool bSpawn; int32 FromPhase; EBarrageMotionTransitionCondition Condition; };
    TArray<FReportEvent> Events;
    Events.Reserve(int32(FMath::Min<int64>(ReservedEvents,INT32_MAX)));
    for (int32 I=0; I<Points.Num(); ++I)
    {
        const FBarragePreviewPoint& Point=Points[I];
        if (Settings->bIncludeExactEmissionEvents && Point.FireTime>=0.0 && Point.FireTime<=DurationSeconds)
            Events.Add({Point.FireTime,I,true,INDEX_NONE,EBarrageMotionTransitionCondition::Age});
        for (const FBarragePreviewMotionEvent& Motion : MotionEvents[I])
            Events.Add({Motion.Time,I,false,Motion.FromPhase,Motion.Condition});
    }
    Events.Sort([](const FReportEvent& A,const FReportEvent& B)
    {
        if (A.Time!=B.Time) return A.Time<B.Time;
        if (A.Index!=B.Index) return A.Index<B.Index;
        return A.bSpawn && !B.bSpawn;
    });
    int32 EventCursor=0;
    for (int64 Step=0; !Settings->bEventRowsOnly && Step<=TimeSteps; Step+=Stride)
    {
        const double Time = FMath::Min(DurationSeconds, double(Step)/Rate);
        while (EventCursor<Events.Num() && Events[EventCursor].Time<=Time+1.e-9)
        {
            const FReportEvent& Event=Events[EventCursor++];
            AddSample(Event.Index,Event.Time, Event.bSpawn ? TEXT("spawn") :
                Event.Condition == EBarrageMotionTransitionCondition::Distance ? TEXT("distance_transition") :
                Event.Condition == EBarrageMotionTransitionCondition::NextEmission ? TEXT("next_emission_transition") :
                TEXT("age_transition"), Event.FromPhase);
        }
        int64 Active=0;
        for (int32 I=0; I<Points.Num(); ++I)
        {
            if (Model.IsAliveAt(I,Time)) { ++Active; AddSample(I,Time,TEXT("sample")); }
        }
        PeakActive=FMath::Max(PeakActive,Active);
        ++Result.Samples;
    }
    while (EventCursor<Events.Num())
    {
        const FReportEvent& Event=Events[EventCursor++];
        AddSample(Event.Index,Event.Time, Event.bSpawn ? TEXT("spawn") :
                Event.Condition == EBarrageMotionTransitionCondition::Distance ? TEXT("distance_transition") :
                Event.Condition == EBarrageMotionTransitionCondition::NextEmission ? TEXT("next_emission_transition") :
                TEXT("age_transition"), Event.FromPhase);
    }
    FlushCsv();
    CsvWriter->Close();
    bCsvWriteFailed = bCsvWriteFailed || CsvWriter->IsError();
    CsvWriter.Reset();
    Spawned=Points.Num();
    FString Configuration = TEXT("BARRAGE PREVIEW CONFIGURATION\n");
    Configuration += TEXT("ReportId = ") + Id + TEXT("\nPattern = ") + Pattern->GetPathName() + TEXT("\n");
    Configuration += FString::Printf(TEXT("PreviewMode = %s\nRequestedDurationSeconds = %.6f\nConfiguredSampleRateHz = %d\nEffectiveSampleStride = %lld\nRowLimit = %lld\nReportEventsOnly = %s\n"),
        bFlightView ? TEXT("Travel") : TEXT("Activation"),DurationSeconds,Rate,Stride,Limit,
        Settings->bEventRowsOnly ? TEXT("true") : TEXT("false"));
    Configuration += TEXT("EngineVersion = ") + FEngineVersion::Current().ToString() + TEXT("\n");
    if (const TSharedPtr<IPlugin> Plugin=IPluginManager::Get().FindPlugin(TEXT("Barrage")))
        Configuration += TEXT("BarragePluginVersion = ") + Plugin->GetDescriptor().VersionName + TEXT("\n");
    Configuration += TEXT("WorldInteractions = not simulated (collision, arbitrary external gravity and gameplay events)\n");
    Configuration += TEXT("TargetProxyCollision = approximate; Destroy-on-Hit proxy may estimate death, never a verified World event\n");
    Configuration += TEXT("RuntimeAllPreview = correlated by source projectile + invocation; World events remain proxy estimates\n");
    Configuration += TEXT("TargetPreview = editor-only; never serialized into Pattern\n");
    const FBarragePreviewTarget& Target=Model.GetTarget();
    Configuration += FString::Printf(TEXT("Target.Enabled = %s\nTarget.PingPong = %s\nTarget.Center = %s\nTarget.HalfRangeCm = %.6f\nTarget.ArcHeightCm = %.6f\nTarget.SpeedCmPerSecond = %.6f\nTarget.CapsuleRadiusCm = %.6f\nTarget.CapsuleHalfHeightCm = %.6f\n"),
        Target.bEnabled?TEXT("true"):TEXT("false"),Target.bPingPong?TEXT("true"):TEXT("false"),
        *Target.Center.ToString(),Target.HalfRangeCm,Target.ArcHeightCm,Target.SpeedCmPerSecond,
        Target.CapsuleRadiusCm,Target.CapsuleHalfHeightCm);
    Configuration += TEXT("Units: all speed properties are serialized in cm/s. Custom Speed editor displays cm/s without automatic m/s conversion.\n");
    Configuration += TEXT("--- Authored Pattern: all serialized fields including hidden defaults ---\n");
    DescribeStruct(Configuration,Pattern->GetClass(),Pattern,TEXT("Pattern."),0);
    if (Pattern->Projectile)
    {
        Configuration += TEXT("\n--- Default Projectile Profile ---\n");
        DescribeStruct(Configuration,Pattern->Projectile->GetClass(),Pattern->Projectile,TEXT("DefaultProfile."),0);
    }
    for (int32 I=0; I<Pattern->Layers.Num(); ++I)
    {
        if (const UBarrageProjectileProfile* Override = Pattern->Layers[I].Projectile)
        {
            Configuration += FString::Printf(TEXT("\n--- Effective Projectile Profile for Layer %d (override) ---\n"),I);
            DescribeStruct(Configuration,Override->GetClass(),Override,TEXT("Profile."),0);
        }
        else if (Pattern->Projectile)
        {
            Configuration += FString::Printf(TEXT("Layer %d effective profile: inherited default profile above\n"),I);
        }
    }
    const auto ConfigurationFindings = BarrageAuthoringAudit::Inspect(Pattern);
    Configuration += FString::Printf(TEXT("\n--- Authoring Prerequisite Audit ---\nWarnings = %d\n"), ConfigurationFindings.Num());
    for (const auto& Finding : ConfigurationFindings)
        Configuration += BarrageAuthoringAudit::Format(Finding) + TEXT("\n");
    Configuration += TEXT("\n--- Correlation Timing Estimates (straight Profile; not World proof) ---\n");
    for (const FString& Evidence : BarrageAuthoringAudit::TimingEvidence(Pattern))
        Configuration += Evidence + TEXT("\n");
    FString Summary = TEXT("BARRAGE PREVIEW REPORT\nReportId = ") + Id + TEXT("\nPattern = ") + Pattern->GetPathName() + TEXT("\n");
    Summary += FString::Printf(TEXT("DurationSeconds = %.3f\nProjectilesScheduled = %lld\nPeakActiveAtSampleTimes = %s\nCSVRows = %lld\nSamples = %d\nMaxEstimatedSpeedCmPerSecond = %.3f\n"),
        DurationSeconds,Spawned,
        * (Settings->bEventRowsOnly ? FString(TEXT("N/A")) : FString::Printf(TEXT("%lld"), PeakActive)),
        Rows,Result.Samples,MaximumSpeed);
    Summary += FString::Printf(TEXT("ConfiguredSampleRateHz = %d\nEffectiveSampleStride = %lld\nReportEventsOnly = %s\n"),Rate,Stride,
        Settings->bEventRowsOnly ? TEXT("true") : TEXT("false"));
    const auto AuditFindings = BarrageAuthoringAudit::Inspect(Pattern);
    Summary += FString::Printf(TEXT("AuthoringAuditWarnings = %d\n"), AuditFindings.Num());
    Summary += TEXT("--- Authoring Prerequisite Audit (advisory, not World proof) ---\n");
    for (const auto& Finding : AuditFindings)
        Summary += BarrageAuthoringAudit::Format(Finding) + TEXT("\n");
    Summary += TEXT("--- Correlation Timing Estimates (straight Profile; not World proof) ---\n");
    for (const FString& Evidence : BarrageAuthoringAudit::TimingEvidence(Pattern))
        Summary += Evidence + TEXT("\n");
    Summary += TEXT("--- Layers ---\n");
    for (int32 L=0; L<Pattern->Layers.Num(); ++L)
    {
        int32 Count=0;
        for (const FBarragePreviewPoint& P : Points) if (P.LayerIndex==L) ++Count;
        const FBarragePatternLayer& Layer=Pattern->Layers[L];
        Summary += FString::Printf(TEXT("Layer %d [%s]: %d emitted, activation=%d, formation=%d blocks, emission=%d blocks, motion=%d blocks\n"),
            L,*Layer.Name,Count,int32(Layer.Activation),Layer.FormationBlocks.Num(),Layer.EmissionBlocks.Num(),Layer.MotionBlocks.Num());
    }
    // Per-layer evidence is useful for linked gameplay scenarios. It is based on
    // actual compiled preview points, not inferred from the layer configuration.
    Summary += TEXT("--- Per-Layer Event Evidence ---\n");
    for (int32 L=0;L<Pattern->Layers.Num();++L)
    {
        int32 Count=0,Transitions=0;
        double First=TNumericLimits<double>::Max(),Last=-1.0;
        for(int32 I=0;I<Points.Num();++I) if(Points[I].LayerIndex==L)
        {
            ++Count;
            First=FMath::Min(First,Points[I].FireTime);
            Last=FMath::Max(Last,Points[I].FireTime);
            Transitions+=MotionEvents[I].Num();
        }
        const FBarragePatternLayer& Layer=Pattern->Layers[L];
        bool bWorldOnly=false;
        for(const auto& Block:Layer.ActivationBlocks)
            if(Block.bEnabled && Block.Kind==EBarrageActivationBlockKind::Trigger &&
                (Block.Trigger==EBarrageLayerActivation::OnProjectileImpact ||
                 Block.Trigger==EBarrageLayerActivation::OnProjectileDeath)) bWorldOnly=true;
        // A Preview Report is not authoritative for World-only events. Explicitly
        // report the verification state rather than interpreting zero as a pass.
        const TCHAR* Verification = bWorldOnly
            ? (Count > 0 ? TEXT("PROXY_ESTIMATE_WORLD_REQUIRED") : TEXT("WORLD_REQUIRED"))
            : TEXT("PREVIEW_OBSERVED");
        Summary += FString::Printf(TEXT("LayerEvidence[%d] count=%d first_emission=%.6f last_emission=%.6f transitions=%d world_event_dependent=%s verification=%s\n"),
            L,Count,Count?First:-1.0,Last,Transitions,bWorldOnly?TEXT("true"):TEXT("false"),Verification);
    }
    Summary += TEXT("VerificationPolicy = PREVIEW_ONLY; PROXY_ESTIMATE_WORLD_REQUIRED is speculative target-proxy output, not a World pass; WORLD_REQUIRED means the event could not be established in preview.\n");
    Summary += FString::Printf(TEXT("ExactPreviewMotionTransitions = %lld\n"),KnownTransitions);
    Summary += TEXT("Note: velocity is derived from preview position deltas; path distance is sampled chord-length approximation.\n");
    Summary += TEXT("Note: all motion transition rows include 1ms one-sided speed estimates before/after the boundary and the authored Exit Speed Policy. Values of -1 mean unavailable. These are NOT authoritative runtime velocity snapshots.\n");
    Summary += TEXT("Note: orbital speed can exceed profile speed during orbit; Exit Speed only controls the handoff into the next Movement Phase, not motion within the orbit.\n");
    if (Settings->bEventRowsOnly) Summary += TEXT("Note: Event-only report intentionally contains no periodic position samples. PeakActiveAtSampleTimes is not measured.\n");
    else if (Stride>1) Summary += TEXT("Warning: output time samples were downsampled to respect the maximum-row budget.\n");
    Summary += TEXT("Note: spawn and preview-observed Age/Distance/NextEmission transition events have exact deterministic preview timestamps. Ordinary sample rows can still show unknown phase for event-driven transitions.\n");
    Summary += TEXT("Note: the report uses deterministic editor-preview assumptions and is not a PIE/world capture.\n");
    Summary += TEXT("PreviewMessage = ") + Model.GetMessage() + TEXT("\n");
    Summary += FString::Printf(TEXT("PreviewTruncated = %s\nUnsupportedGravity = %s\n"),Model.IsTruncated()?TEXT("true"):TEXT("false"),Model.HasUnsupportedGravity()?TEXT("true"):TEXT("false"));
    const FString ConfigPath=FPaths::Combine(Folder,TEXT("Configuration.txt"));
    const FString SummaryPath=FPaths::Combine(Folder,TEXT("Summary.txt"));
    int32 ProxyHits=0;
    for (int32 I=0; I<Points.Num(); ++I)
        if (Model.GetImpactTime(I)>=0.0 && Model.GetImpactTime(I)<=DurationSeconds) ++ProxyHits;
    Summary += FString::Printf(TEXT("EditorTargetProxyPredictedHits = %d\n"),ProxyHits);
    Summary += TEXT("--- First 32 preview-observed motion transitions ---\n");
    int32 Displayed=0;
    for (int32 I=0; I<Points.Num() && Displayed<32; ++I)
    {
        for (const FBarragePreviewMotionEvent& Event : MotionEvents[I])
        {
            if (Displayed>=32) break;
            const FBarrageMotionPhase& Phase = Points[I].MotionProgram.Phases[Event.FromPhase];
            const TCHAR* PolicyName = TEXT("Unknown");
            switch (Phase.ExitSpeedPolicy)
            {
                case EBarrageTransitionSpeedPolicy::PreserveVelocity: PolicyName=TEXT("PreserveVelocity"); break;
                case EBarrageTransitionSpeedPolicy::ProfileSpeed: PolicyName=TEXT("ProfileSpeed"); break;
                case EBarrageTransitionSpeedPolicy::CustomSpeed: PolicyName=TEXT("CustomSpeed"); break;
            }
            const double T=Event.Time;
            const double Probe=0.001;
            const double SpeedBefore = T-Probe>=Points[I].FireTime ?
                (Model.EvaluatePosition(I,T)-Model.EvaluatePosition(I,T-Probe)).Size()/Probe : -1.0;
            const double SpeedAfter = T+Probe<Points[I].FireTime+Points[I].Lifetime ?
                (Model.EvaluatePosition(I,T+Probe)-Model.EvaluatePosition(I,T)).Size()/Probe : -1.0;
            const TCHAR* ConditionName=Event.Condition==EBarrageMotionTransitionCondition::Distance ? TEXT("Distance") :
                Event.Condition==EBarrageMotionTransitionCondition::NextEmission ? TEXT("NextEmission") : TEXT("Age");
            Summary += FString::Printf(TEXT("t=%.6f projectile=%d layer=%d phase=%d -> %d (%s), policy=%s, estimated_before=%.3f cm/s, estimated_after=%.3f cm/s\n"),
                T,I,Points[I].LayerIndex,Event.FromPhase,Event.ToPhase,ConditionName,PolicyName,SpeedBefore,SpeedAfter);
            ++Displayed;
        }
    }
    const bool bOk=!bCsvWriteFailed && Save(ConfigPath,Configuration) &&
        (!Settings->bGenerateSummary || Save(SummaryPath,Summary));
    if (!bOk)
    {
        IFileManager::Get().Delete(*CsvPath);
        IFileManager::Get().Delete(*ConfigPath);
        IFileManager::Get().Delete(*SummaryPath);
        Result.Message=TEXT("Could not write all report files. Check directory permissions and free space.");
        return Result;
    }
    Result.bSuccess=true;
    Result.Rows=Rows;
    Result.Message=FString::Printf(TEXT("Wrote %lld projectile samples to %s"),Rows,*Folder);
    return Result;
}
