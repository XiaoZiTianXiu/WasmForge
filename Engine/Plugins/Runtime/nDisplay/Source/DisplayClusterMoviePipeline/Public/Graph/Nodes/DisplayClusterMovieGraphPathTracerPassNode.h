// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "DisplayClusterRootActor.h"
#include "DisplayClusterMoviePipelineEnums.h"
#include "Graph/Nodes/MovieGraphPathTracerPassNode.h"

#include "DisplayClusterMovieGraphPathTracerPassNode.generated.h"

/**
 * Movie Graph PathTracer render pass node for nDisplay.
 */
UCLASS(BlueprintType)
class DISPLAYCLUSTERMOVIEPIPELINE_API UDisplayClusterMovieGraphPathTracerRenderPassNode : public UMovieGraphPathTracerRenderPassNode
{
	GENERATED_BODY()

public:
	UDisplayClusterMovieGraphPathTracerRenderPassNode();
	~UDisplayClusterMovieGraphPathTracerRenderPassNode();

	//~ Begin UObject
	virtual void PostLoad() override;
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;
	//~ End UObject

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;

	//~ Begin UObject
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject
#endif

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_OutputMethod : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_ResolutionScale : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_OutputResolution : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bApplyWarpBlend : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bIncludeICVFXCameras : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bIncludeLightCardsAndChromakey : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_RootActorRef : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_AllowedViewportNamesList : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_AllowedNodeNamesList : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_StereoMode : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_OverscanMode : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bIncludeOCIO : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_EXRLayerGrouping : 1;

public:
	/** Determines how nDisplay renders output: per-viewport, via output mapping layout, or via projection policy. */
	UPROPERTY(BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "nDisplay Output Method", EditCondition = "bOverride_OutputMethod"))
	EDisplayClusterMoviePipelineOutputMethod OutputMethod = EDisplayClusterMoviePipelineOutputMethod::PerViewportOutput;

	/** Controls how nDisplay viewports are grouped into multi-layer EXR files. */
	UPROPERTY(BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "EXR Layer Grouping", EditCondition = "bOverride_EXRLayerGrouping"))
	EDisplayClusterMoviePipelineEXRLayerGrouping EXRLayerGrouping = EDisplayClusterMoviePipelineEXRLayerGrouping::None;

	/** Uniform scale applied to the viewport resolution before rendering. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Resolution Scale", ClampMin = "0.01", UIMin = "0.1", UIMax = "1.0", EditCondition = "bOverride_ResolutionScale"))
	float ResolutionScale = 1.f;

	/** Overrides the output resolution. */
	UPROPERTY(BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Override Output Resolution", EditCondition = "bOverride_OutputResolution"))
	FIntPoint OutputResolution = FIntPoint::ZeroValue;

	/** Stereo rendering mode for this pass. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Stereo Mode", EditCondition = "bOverride_StereoMode"))
	EDisplayClusterMoviePipelineStereoMode StereoMode = EDisplayClusterMoviePipelineStereoMode::None;

	/** Selects the overscan source: MRP default or nDisplay viewport overscan. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Overscan Mode", EditCondition = "bOverride_OverscanMode"))
	EDisplayClusterMoviePipelineOverscanMode OverscanMode = EDisplayClusterMoviePipelineOverscanMode::Default;

	/**
	 * Applies the OpenColorIO configured in the nDisplay.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Include OCIO", EditCondition = "bOverride_bIncludeOCIO"))
	bool bIncludeOCIO = false;

	/**
	 * Controls Warp Blend and ICVFX compositing in the rendered output.
	 *
	 * When enabled, Warp Blend is applied and only viewports visible in the final
	 * backbuffer are included, with ICVFX content composited into the output.
	 *
	 * When disabled, viewports are output as separate layers without Warp Blend.
	 * Light cards and chromakey are rendered only in their dedicated layers,
	 * excluding them from the outer viewport and inner frustum layers.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay|Warp Blend and ICVFX Content", meta = (DisplayName = "Apply Warp Blend and Composite ICVFX", EditCondition = "bOverride_bApplyWarpBlend"))
	bool bApplyWarpBlend = true;

	/** Renders the ICVFX cameras (inner frustum). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay|Warp Blend and ICVFX Content", meta = (DisplayName = "Include ICVFX Cameras", EditCondition = "bOverride_bIncludeICVFXCameras"))
	bool bIncludeICVFXCameras = true;

	/** Renders the ICVFX light cards and chromakey. Light cards render without ICVFX cameras; chromakey requires them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay|Warp Blend and ICVFX Content", meta = (DisplayName = "Include Light Cards and Chromakey", EditCondition = "bOverride_bIncludeLightCardsAndChromakey"))
	bool bIncludeLightCardsAndChromakey = true;

	/**
	 * Reference to the DisplayCluster Root Actor to use for this render.
	 * If not set, the first available ADisplayClusterRootActor in the scene is used.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Override nDisplay Actor", EditCondition = "bOverride_RootActorRef"))
	TSoftObjectPtr<ADisplayClusterRootActor> RootActorRef;

	/**
	 * Container with DCRA instance class: for using multiple instances of DCRA of the same class in multiple scenes.
	 * Set from RootActorRef whenever that actor is loaded (on edit, load, save and render). When RootActorRef doesn't
	 * resolve (e.g. rendering another map), a stage of this class in the rendered world is used.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	TSoftClassPtr<ADisplayClusterRootActor> RootActorClassRef;

	/** Render only viewports from this list. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Render Selected Viewports Only", EditCondition = "bOverride_AllowedViewportNamesList"))
	TArray<FString> AllowedViewportNamesList;

	/** Render only nodes from this list. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Render Selected Nodes Only", EditCondition = "bOverride_AllowedNodeNamesList"))
	TArray<FString> AllowedNodeNamesList;

protected:
	//~ Begin UMovieGraphRenderPassNode
	virtual void UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const override;
	virtual void GetFormatResolveArgs(FMovieGraphResolveArgs& OutMergedFormatArgs, const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier) const override;
	virtual TSharedPtr<FMovieGraphRenderCameraSource> CreateRenderCameraSourceImpl(const UMovieGraphPipeline* InMovieGraphPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig) override;
	virtual TSharedPtr<FMovieGraphRenderCameraSource> GetRenderCameraSourceImpl() const override { return RenderCameraSource; }
	//~ End UMovieGraphRenderPassNode

	//~ Begin UMovieGraphImagePassBaseNode
	virtual TUniquePtr<UE::MovieGraph::Rendering::FMovieGraphImagePassBase> CreateInstance() const override;
	virtual bool GetAllowOCIO() const override;
	//~ End UMovieGraphImagePassBaseNode

private:
	// Implements the logic shared with UDisplayClusterMovieGraphDeferredRenderPassNode.
	friend struct FDisplayClusterMovieGraphRenderPassNodeHelper;

	// Non-CDO only; null on the CDO and valid for the lifetime of the active shot pipeline.
	TSharedPtr<FMovieGraphRenderCameraSource> RenderCameraSource;

	// Guards CreateRenderCameraSourceImpl() so it runs exactly once per shot.
	bool bRenderCameraSourceInitialized = false;

#if WITH_EDITORONLY_DATA
	// Replaced by bOverride_bApplyWarpBlend and bApplyWarpBlend. UHT strips the _DEPRECATED suffix from the
	// reflected name, so these load from the original serialized names and are migrated in PostLoad().
	UPROPERTY()
	uint8 bOverride_WarpBlendMode_DEPRECATED : 1;

	UPROPERTY()
	EDisplayClusterMoviePipelineWarpBlendMode WarpBlendMode_DEPRECATED = EDisplayClusterMoviePipelineWarpBlendMode::WarpBlend;
#endif
};
