// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieGraphImageSequenceOutputNode.h"

#include "MovieGraphPSDOutputNode.generated.h"

#define UE_API MOVIERENDERGRAPHPSD_API

UENUM(BlueprintType)
enum class EMovieGraphPSDBitDepth : uint8
{
	/** Match the highest bit depth of the source images. */
	Auto,
	BitDepth8 UMETA(DisplayName = "8-bit"),
	BitDepth16 UMETA(DisplayName = "16-bit"),
	BitDepth32 UMETA(DisplayName = "32-bit Float", ToolTip = "Preserves unclamped floating-point data.")
};

UENUM(BlueprintType)
enum class EMovieGraphPSDCompression : uint8
{
	Raw UMETA(DisplayName = "Raw"),
	RLE,
	ZIP,
	ZIPPrediction UMETA(DisplayName = "ZIP with Prediction")
};

/** Image sequence output node that writes one layer per PSD file. */
UCLASS(MinimalAPI, meta=(PrioritizeCategories="PSD OCIO"))
class UMovieGraphImageSequenceOutputNode_PSD : public UMovieGraphImageSequenceOutputNode, public IMovieGraphEvaluationNodeInjector
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphImageSequenceOutputNode_PSD();

	UE_API virtual void OnReceiveImageDataImpl(
		UMovieGraphPipeline* InPipeline,
		UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData,
		const TSet<FMovieGraphRenderDataIdentifier>& InMask) override;

	UE_API virtual bool CanBeAddedByUser() const override;

	UE_API virtual bool GetNodeValidationErrors(
		const FName& InBranchName,
		const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
		TArray<FText>& OutValidationErrors) const override;

#if WITH_EDITOR
	UE_API virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	UE_API virtual FText GetKeywords() const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
#endif

	virtual void InjectNodesPostEvaluation(
		const FName& InBranchName,
		UMovieGraphEvaluatedConfig* InEvaluatedConfig,
		TArray<UMovieGraphSettingNode*>& OutInjectedNodes) override;

	virtual void UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const override;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_BitDepth : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_Compression : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bEnableBurnIn : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_BurnInClass : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bCompositeOntoFinalImage : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_BurnInFileNameFormat : 1;

	/** Channel depth of the PSD document. Auto matches the highest bit depth of the source images. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PSD", meta = (EditCondition = "bOverride_BitDepth"))
	EMovieGraphPSDBitDepth BitDepth = EMovieGraphPSDBitDepth::Auto;

	/** The type of lossless compression applied to the PSD. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PSD", meta = (EditCondition = "bOverride_Compression"))
	EMovieGraphPSDCompression Compression = EMovieGraphPSDCompression::ZIP;

	/** If true, this output node will also generate a burn-in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Burn In", meta = (EditCondition = "bOverride_bEnableBurnIn"))
	bool bEnableBurnIn = false;

	/** The widget that the burn-in should use. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Burn In", meta = (MetaClass="/Script/MovieRenderPipelineCore.MovieGraphBurnInWidget", EditCondition = "bOverride_BurnInClass"))
	FSoftClassPath BurnInClass = FSoftClassPath(TEXT("/MovieRenderPipeline/Blueprints/Graph/DefaultGraphBurnIn.DefaultGraphBurnIn_C"));

	/** If true, composite the generated burn-in onto the PSD layer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Burn In", meta = (EditCondition = "bOverride_bCompositeOntoFinalImage"))
	bool bCompositeOntoFinalImage = true;

	/** File name used when the burn-in is written separately. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Burn In", meta = (EditCondition = "bOverride_BurnInFileNameFormat", MrgTokenAutocomplete))
	FString BurnInFileNameFormat = TEXT("{sequence_name}.{layer_name}.BurnIn.{frame_number}");
};

/** Image sequence output node that writes all eligible passes as layers in one PSD. */
UCLASS(MinimalAPI, meta=(PrioritizeCategories="PSD OCIO"))
class UMovieGraphImageSequenceOutputNode_MultiLayerPSD : public UMovieGraphImageSequenceOutputNode_PSD
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphImageSequenceOutputNode_MultiLayerPSD();

	UE_API virtual EMovieGraphBranchRestriction GetBranchRestriction() const override;

	UE_API virtual void OnReceiveImageDataImpl(
		UMovieGraphPipeline* InPipeline,
		UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData,
		const TSet<FMovieGraphRenderDataIdentifier>& InMask) override;

#if WITH_EDITOR
	UE_API virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	UE_API virtual FText GetBasicConfigShortDisplayName() const override;
	UE_API virtual FText GetKeywords() const override;
	UE_API virtual FText GetMenuCategory() const override;
#endif

	virtual void InjectNodesPostEvaluation(
		const FName& InBranchName,
		UMovieGraphEvaluatedConfig* InEvaluatedConfig,
		TArray<UMovieGraphSettingNode*>& OutInjectedNodes) override;

	virtual void UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const override;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_BurnInLayerNameFormat : 1;

	/** Editable layer name used for the generated burn-in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Burn In", meta = (DisplayAfter = "BurnInClass", EditCondition = "bOverride_BurnInLayerNameFormat"))
	FString BurnInLayerNameFormat = TEXT("BurnIn");
};

#undef UE_API
