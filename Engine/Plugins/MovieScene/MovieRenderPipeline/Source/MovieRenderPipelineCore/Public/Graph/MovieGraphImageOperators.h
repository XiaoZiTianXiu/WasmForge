// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "ImageWriteTask.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "MovieGraphImageOperators.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

namespace UE::MovieGraph
{
	struct FMovieGraphSampleState;
}

/** An operation on an image's pixels, made by a UMovieGraphImageOperator. It can run on any thread. */
using FMovieGraphImageOperation = TFunction<void(FImagePixelData*)>;

/** A channel of an image. */
UENUM(BlueprintType)
enum class EMovieGraphImageChannel : uint8
{
	Red,
	Green,
	Blue,
	Alpha
};

/** The outputs that apply a post-process pass's image operators. */
UENUM(BlueprintType)
enum class EMovieGraphImageOperatorOutputs : uint8
{
	/**
	 * Outputs that store integers: PNG, JPEG, BMP, 8- and 16-bit PSD, and video. Outputs that store floats keep the pass's values: EXR,
	 * and 32-bit PSD, which a PSD at Auto bit depth is for a pass with operators.
	 */
	IntegerOutputs,

	/** Every output. */
	AllOutputs
};

/**
 * An operation that outputs apply to a post-process pass's pixels before writing them, such as mapping a depth pass to 0-1 so that it can
 * be viewed as a PNG. A pass lists its operators in FMoviePipelinePostProcessPass::Operators, and each output applies them in that order to
 * the pass's merged samples, for every frame. Operators run on the CPU once samples and tiles are accumulated, so they can examine the
 * whole frame's pixels, as Remap does to find a range in the image. Math that needs only one pixel at a time is much faster in the pass's
 * post-process material, on the GPU. Operators work on pixels with more than 8 bits per channel: 8-bit pixels are written unchanged.
 * Outputs that store integers then encode the results as sRGB, as they do every pass's pixels.
 */
UCLASS(MinimalAPI, Abstract, BlueprintType, EditInlineNew, DefaultToInstanced, CollapseCategories)
class UMovieGraphImageOperator : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Returns the operation, with this operator's settings copied in. This is called on the game thread and outputs can run the operation
	 * on other threads, so the operation must not refer to this object.
	 */
	[[nodiscard]] virtual FMovieGraphImageOperation MakeOperation() const PURE_VIRTUAL(UMovieGraphImageOperator::MakeOperation, return FMovieGraphImageOperation(););
};

/** Copies one channel into red, green and blue, making a gray image of it. Alpha is unchanged. */
UCLASS(MinimalAPI, meta = (DisplayName = "Channel To Gray"))
class UMovieGraphImageOperator_ChannelToGray : public UMovieGraphImageOperator
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual FMovieGraphImageOperation MakeOperation() const override;

	/** The channel that is copied into red, green and blue. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EMovieGraphImageChannel Channel = EMovieGraphImageChannel::Red;
};

/**
 * Replaces each red, green and blue value above zero with its reciprocal (1/value), so that in a depth pass near is high. Values of zero
 * and below are unchanged, and so is alpha.
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Reciprocal"))
class UMovieGraphImageOperator_Reciprocal : public UMovieGraphImageOperator
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual FMovieGraphImageOperation MakeOperation() const override;
};

/** Where UMovieGraphImageOperator_Remap's range comes from. */
UENUM(BlueprintType)
enum class EMovieGraphRemapRange : uint8
{
	/** From Range Min to Range Max. */
	Fixed,

	/** From the lowest counted value to the highest. */
	MinMax UMETA(DisplayName = "Min To Max"),

	/** From the counted value at Low Percentile to the counted value at High Percentile. */
	Percentiles
};

/** The values UMovieGraphImageOperator_Remap counts. */
UENUM(BlueprintType)
enum class EMovieGraphRemapCountedValues : uint8
{
	/** Every finite value. */
	Finite,

	/** Finite values above zero, such as the pixels of a depth pass that have depth. */
	AboveZero
};

/**
 * Maps red, green and blue from a range to 0-1, clamping values outside it. The range is fixed, or found in the image from the counted
 * values of the Range Channel: from the lowest to the highest, or from one percentile to another. A range found in the image is found again
 * for every frame, by each output after it crops the image, so a sequence that needs one range throughout uses a fixed range. A fixed or
 * percentile range given from high to low inverts the mapping. A pixel whose Range Channel value isn't counted becomes 0 in red, green and
 * blue, and so does every pixel when a range found in the image has fewer than two counted values. Alpha is unchanged.
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Remap"))
class UMovieGraphImageOperator_Remap : public UMovieGraphImageOperator
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual FMovieGraphImageOperation MakeOperation() const override;

	/** Where the range that is mapped to 0-1 comes from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EMovieGraphRemapRange Range = EMovieGraphRemapRange::Percentiles;

	/** The value that is mapped to 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "Range == EMovieGraphRemapRange::Fixed", EditConditionHides))
	float RangeMin = 0.f;

	/** The value that is mapped to 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "Range == EMovieGraphRemapRange::Fixed", EditConditionHides))
	float RangeMax = 1.f;

	/** The percentile (0-100) of the counted values that is mapped to 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "Range == EMovieGraphRemapRange::Percentiles", EditConditionHides, ClampMin = "0", ClampMax = "100", UIMin = "0", UIMax = "100"))
	float LowPercentile = 1.f;

	/** The percentile (0-100) of the counted values that is mapped to 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "Range == EMovieGraphRemapRange::Percentiles", EditConditionHides, ClampMin = "0", ClampMax = "100", UIMin = "0", UIMax = "100"))
	float HighPercentile = 98.f;

	/** The channel whose values decide which pixels are counted, and give the range when it is found in the image. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EMovieGraphImageChannel RangeChannel = EMovieGraphImageChannel::Red;

	/** Which values of the Range Channel are counted. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EMovieGraphRemapCountedValues CountedValues = EMovieGraphRemapCountedValues::Finite;
};

namespace UE::MovieGraph
{
	/** Returns the operations of InOperators in order, skipping empty entries. Call it on the game thread. */
	[[nodiscard]] UE_API TArray<FMovieGraphImageOperation> MakeImageOperations(TConstArrayView<TObjectPtr<UMovieGraphImageOperator>> InOperators);

	/**
	 * Adds the image operations of InSampleState to InOutPreProcessors if the output applies them: outputs that store integers always do,
	 * and outputs that store floats when the pass's Operator Outputs is All Outputs. Outputs call it before quantizing.
	 */
	UE_API void AddImageOperations(const FMovieGraphSampleState& InSampleState, bool bInOutputStoresFloats, TArray<FPixelPreProcessor>& InOutPreProcessors);
}

#undef UE_API
