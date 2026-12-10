// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieGraphApvEncoderNode.h"

#include "MovieGraphTmvEncoderNode.generated.h"

/**
 * Selection of the output types, defined as the extension (apv1, tmv). 
 * @remark This enum is different conceptually then the internal tmv output format which is 
 * a muxer enum (container, file sequence) not directly related to file extensions.
 */
UENUM(BlueprintType)
enum class ETmvEncoderNodeOutputType : uint8
{
	/** Output each frame as a separate file in Apv1 format. */
	Apv1ImageSequence UMETA(DisplayName="APV1 Image Sequence"),
	/** Mux freams into a single tmv container file. */
	TmvVideoFile UMETA(DisplayName="TMV Video File"),
};

/** A node which can output TMV (Tiled-Mipmap Video) files using the APV encoder. */
UCLASS(BlueprintType)
class UMovieGraphTmvEncoderNode final : public UMovieGraphApvEncoderNode
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetKeywords() const override;

	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

	//~ Begin UMovieGraphSettingNode
	virtual void UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const override;
	//~ End UMovieGraphSettingNode

protected:
	//~ Begin UMovieGraphVideoOutputNode
	virtual const TCHAR* GetFilenameExtension() const override;
	//~ End UMovieGraphVideoOutputNode

	//~ Begin UMovieGraphApvEncoderNode
	virtual ETmvMediaTranscodeOutputFormat GetTranscodeOutputFormat() const override;
	virtual FName GetMuxerName() const override;
	virtual bool IsMipMappingEnabled() const override;
	virtual FString GetBurnInOutputName() const override;
	//~ End UMovieGraphApvEncoderNode

public:
	// --- Override bits ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_OutputType : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Overrides, meta = (InlineEditConditionToggle))
	uint8 bOverride_bEnableMipMapping : 1;

	// --- Output Format ---

	/** Select whether to output a single TMV container file or individual files per frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "File Output", meta = (EditCondition = "bOverride_OutputType", DisplayPriority = 100))
	ETmvEncoderNodeOutputType OutputType = ETmvEncoderNodeOutputType::TmvVideoFile;

	// --- APV Encoder Settings ---

	/**
	 * If checked, mip maps will be generated and encoded in the final destination.
	 * The encoder may restrict the generated mip chain depending on the format requirements.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "APV", meta = (EditCondition = "bOverride_bEnableMipMapping"))
	bool bEnableMipMapping = true;
};
