// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieGraphNode.h"
#include "MovieGraphDebugNode.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

/** A node which configures various debug settings that may be useful when debugging an issue. */
UCLASS(MinimalAPI)
class UMovieGraphDebugSettingNode : public UMovieGraphSettingNode
{
	GENERATED_BODY()

public:
	UMovieGraphDebugSettingNode() = default;

	virtual EMovieGraphBranchRestriction GetBranchRestriction() const override { return EMovieGraphBranchRestriction::Globals; }

#if WITH_EDITOR
	UE_API virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	UE_API virtual FText GetMenuCategory() const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
#endif

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bCaptureFramesWithRenderDoc : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_RenderDocCaptureFrame : 1;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bCaptureUnrealInsightsTrace : 1;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_UnrealInsightsTraceFileNameFormat : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bCaptureFramesWithDumpGpu : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_DumpGpuCaptureFrameStart : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_DumpGpuCaptureFrameStop : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_DumpGpuCaptureFilePathFormat : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_DumpGpuCaptureUnifiedPassResourceFilters : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bCaptureRHIResourceSnapshot : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_RHIResourceSnapshotCaptureFrame : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_RHIResourceSnapshotFileNameFormat : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bOpenRHIResourceSnapshotAfterRender : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bCaptureRHIResourceSnapshotOnGPUOOM : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_RHIResourceSnapshotOOMFileNameFormat : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bCaptureMemreport : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_MemreportCaptureFrame : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bFullMemreport : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_MemreportFileNameFormat : 1;

	/**
	* If true, automatically trigger RenderDoc to capture rendering information. RenderDoc plugin must be enabled, 
	* and the editor must have been launched with -AttachRenderDoc. Resulting capture will be in /Saved/RenderDocCaptures.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderDoc", meta = (EditCondition = "bOverride_bCaptureFramesWithRenderDoc"))
	bool bCaptureFramesWithRenderDoc;

	/**
	* If bCaptureFramesWithRenderDoc is true, which frame (on the root Sequencer time line) should we capture data for?
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderDoc", meta = (EditCondition = "bOverride_RenderDocCaptureFrame"))
	int32 RenderDocCaptureFrame;
	
	/** 
	* If true, automatically capture an Unreal Insights trace file for the duration of the render.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Unreal Insights", meta = (EditCondition = "bOverride_bCaptureUnrealInsightsTrace"))
	bool bCaptureUnrealInsightsTrace;

	/** 
	* If bCaptureUnrealInsightsTrace is true, name of the UnrealInsights trace.
	* Resulting capture will be in the global Output Directory for the job.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Unreal Insights", meta = (EditCondition = "bOverride_UnrealInsightsTraceFileNameFormat", MrgTokenAutocomplete))
	FString UnrealInsightsTraceFileNameFormat = TEXT("{sequence_name}_UnrealInsights");

	/** 
	* If true, automatically trigger DumpGPU to capture rendering information.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DumpGPU", meta = (EditCondition = "bOverride_bCaptureFramesWithDumpGpu"))
	bool bCaptureFramesWithDumpGpu;

	/**
	* If bCaptureFramesWithDumpGpu is true, from which included frame (on the root Sequencer time line) start index should we capture? No start bound if negative.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DumpGPU", meta = (EditCondition = "bOverride_DumpGpuCaptureFrameStart"))
	int32 DumpGpuCaptureFrameStart = -1;

	/**
	* If bCaptureFramesWithDumpGpu is true, up to which excluded frame (on the root Sequencer time line) stop index should we capture? No stop bound if negative.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DumpGPU", meta = (EditCondition = "bOverride_DumpGpuCaptureFrameStop"))
	int32 DumpGpuCaptureFrameStop = -1;

	/**
	* If bCaptureFramesWithDumpGpu is true, name of the output directory for the capture (related to frame output directory).
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DumpGPU", meta = (EditCondition = "bOverride_DumpGpuCaptureFilePathFormat", MrgTokenAutocomplete))
	FString DumpGpuCaptureFilePathFormat = TEXT("{sequence_name}.{frame_number}_DumpGPU");

	/**
	* If bCaptureFramesWithDumpGpu is true, wildcard enabled filters to apply to the path of the passes to dump.
	* Syntax: Separate pass names to resources with "@". Filter multiple passes:resources by separating them with "|" 
	* Example: "*TileClassificationMark*@StochasticLighting.EncodedReprojectionVector|*TemporalAccumulation*@MegaLights.ResolvedDiffuseLighting"
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DumpGPU", meta = (EditCondition = "bOverride_DumpGpuCaptureUnifiedPassResourceFilters"))
	FString DumpGpuCaptureUnifiedPassResourceFilters = TEXT("*");

	/**
	* If true, writes a Render Resource Viewer-compatible RHI resource snapshot for a specific rendered frame.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RHI Resource Snapshot", DisplayName = "Capture RHI Resource Snapshot", meta = (EditCondition = "bOverride_bCaptureRHIResourceSnapshot"))
	bool bCaptureRHIResourceSnapshot = false;

	/**
	* If capturing a RHI snapshot, this is the frame (on the root Sequencer timeline) that should be used for capture.
	* When not overridden, the snapshot is captured on the first rendered frame instead.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RHI Resource Snapshot", DisplayName = "Snapshot Capture Frame", meta = (EditCondition = "bOverride_RHIResourceSnapshotCaptureFrame"))
	int32 RHIResourceSnapshotCaptureFrame = 1;

	/**
	* If capturing a RHI snapshot, this is the name of the generated snapshot file.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RHI Resource Snapshot", DisplayName = "Snapshot File Name Format", meta = (EditCondition = "bOverride_RHIResourceSnapshotFileNameFormat", MrgTokenAutocomplete))
	FString RHIResourceSnapshotFileNameFormat = TEXT("{sequence_name}.{frame_number}_RHIResourceSnapshot");

	/**
	* If true, opens the captured RHI resource snapshot in the Render Resource Viewer after the render finishes.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RHI Resource Snapshot", DisplayName = "Open Snapshot After Render", meta = (EditCondition = "bOverride_bOpenRHIResourceSnapshotAfterRender"))
	bool bOpenRHIResourceSnapshotAfterRender = true;

	/**
	* If true, attempts to write RHI resource snapshot when D3D reports GPU OOM (Out of Memory).
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RHI Resource Snapshot", DisplayName = "Capture Snapshot on GPU OOM", meta = (EditCondition = "bOverride_bCaptureRHIResourceSnapshotOnGPUOOM"))
	bool bCaptureRHIResourceSnapshotOnGPUOOM = false;

	/**
	* If capturing a GPU OOM snapshot, this is the name of the output file for the snapshot.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RHI Resource Snapshot", DisplayName = "GPU OOM Snapshot File Name Format", meta = (EditCondition = "bOverride_RHIResourceSnapshotOOMFileNameFormat", MrgTokenAutocomplete))
	FString RHIResourceSnapshotOOMFileNameFormat = TEXT("{sequence_name}.{frame_number}_GPUOOM_RHIResourceSnapshot");

	/**
	* If true, writes a memreport (the output of the MemReport console command) for a specific rendered frame.
	* Note that capturing a memreport garbage collects and flushes rendering, which stalls the frame it fires on.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memreport", DisplayName = "Capture Memreport", meta = (EditCondition = "bOverride_bCaptureMemreport"))
	bool bCaptureMemreport = false;

	/**
	* If capturing a memreport, this is the frame (on the root Sequencer timeline) that should be used for capture.
	* When not overridden, the memreport is captured on the first rendered frame instead.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memreport", DisplayName = "Memreport Capture Frame", meta = (EditCondition = "bOverride_MemreportCaptureFrame"))
	int32 MemreportCaptureFrame = 1;

	/**
	* If capturing a memreport, whether to capture the full report (the MemReport -full command set) instead of the smaller default command set.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memreport", DisplayName = "Full Memreport", meta = (EditCondition = "bOverride_bFullMemreport"))
	bool bFullMemreport = true;

	/**
	* If capturing a memreport, this is the name of the generated memreport file.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memreport", DisplayName = "Memreport File Name Format", meta = (EditCondition = "bOverride_MemreportFileNameFormat", MrgTokenAutocomplete))
	FString MemreportFileNameFormat = TEXT("{sequence_name}.{frame_number}_Memreport");
};

#undef UE_API
