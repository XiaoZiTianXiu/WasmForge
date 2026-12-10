// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Curves/RichCurve.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "CurveAtlasToolset.generated.h"

class UCurveLinearColor;
class UCurveLinearColorAtlas;

/** One of the four channels of a gradient's underlying curves. */
UENUM()
enum class EColorCurveChannel : uint8
{
	Red,
	Green,
	Blue,
	Alpha
};

/**
 * A point on a gradient where red, green and blue are all keyed at the same time.
 */
USTRUCT(BlueprintType)
struct FColorGradientStop
{
	GENERATED_BODY()

	/** Position along the gradient. Atlas rows bake the range 0 to 1; stops outside it never reach the texture. */
	UPROPERTY()
	float Time = 0.0f;

	/** Color at this stop. The alpha component is ignored; alpha is a separate track. */
	UPROPERTY()
	FLinearColor Color = FLinearColor::White;

	/** How the gradient interpolates from this stop to the next. */
	UPROPERTY()
	TEnumAsByte<ERichCurveInterpMode> InterpMode = RCIM_Linear;
};

/**
 * A point on a gradient where alpha is keyed.
 */
USTRUCT(BlueprintType)
struct FAlphaGradientStop
{
	GENERATED_BODY()

	/** Position along the gradient. Atlas rows bake the range 0 to 1; stops outside it never reach the texture. */
	UPROPERTY()
	float Time = 0.0f;

	/** Opacity at this stop. */
	UPROPERTY()
	float Alpha = 1.0f;

	/** How the gradient interpolates from this stop to the next. */
	UPROPERTY()
	TEnumAsByte<ERichCurveInterpMode> InterpMode = RCIM_Linear;
};

/**
 * Creates and edits curve atlas assets and the linear color gradients they contain. An atlas bakes
 * each of its gradients into one row of a lookup texture that materials sample with a Curve Atlas
 * Row Parameter node, and re-bakes that row whenever the gradient changes. Gradients are edited as
 * color stops and alpha stops, mirroring the gradient editor, or as raw curve keys when a gradient's
 * curves cannot be expressed as stops.
 */
UCLASS(BlueprintType, MinimalAPI)
class UCurveAtlasToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Creates a new curve atlas asset containing no gradients.
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @param TextureSize Width in pixels that each gradient is baked to. Must be at least 2.
	 * @return The created atlas.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static UCurveLinearColorAtlas* CreateAtlas(
		const FString& FolderPath, const FString& AssetName, int32 TextureSize = 64);

	/**
	 * Returns the gradients of an atlas in row order.
	 * @param Atlas The atlas to read.
	 * @return The gradients, where a gradient's position in the array is its row index in the atlas.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveAtlasToolset")
	static TArray<UCurveLinearColor*> GetGradients(UCurveLinearColorAtlas* Atlas);

	/**
	 * Replaces the gradients of an atlas, rebuilding its texture once.
	 * @param Atlas The atlas to modify.
	 * @param Gradients The gradients to place in the atlas, in row order. Must not contain nulls or
	 *        duplicates.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static void SetGradients(UCurveLinearColorAtlas* Atlas, const TArray<UCurveLinearColor*>& Gradients);

	/**
	 * Appends a gradient to an atlas as a new final row.
	 * @param Atlas The atlas to modify.
	 * @param Gradient The gradient to append. Must not already be in the atlas.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static void AddGradient(UCurveLinearColorAtlas* Atlas, UCurveLinearColor* Gradient);

	/**
	 * Removes a gradient from an atlas, shifting later rows up to fill the gap.
	 * @param Atlas The atlas to modify.
	 * @param Gradient The gradient to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static void RemoveGradient(UCurveLinearColorAtlas* Atlas, UCurveLinearColor* Gradient);

	/**
	 * Creates a new linear color gradient asset, seeded with an opaque black-to-white ramp.
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @return The created gradient.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static UCurveLinearColor* CreateGradient(const FString& FolderPath, const FString& AssetName);

	/**
	 * Returns the color stops of a gradient in time order. Only gradients whose red, green and blue
	 * curves share key times, interpolation modes and derived tangents form stops; GetChannelKeys
	 * reads any other gradient.
	 * @param Gradient The gradient to read.
	 * @return The color stops, or an empty array if the gradient has no color keys.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveAtlasToolset")
	static TArray<FColorGradientStop> GetColorStops(UCurveLinearColor* Gradient);

	/**
	 * Replaces the color stops of a gradient, leaving its alpha keys untouched.
	 * @param Gradient The gradient to modify.
	 * @param Stops The stops to set, ordered by strictly increasing time. Empty clears the
	 *        gradient's color keys, leaving it black.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static void SetColorStops(UCurveLinearColor* Gradient, const TArray<FColorGradientStop>& Stops);

	/**
	 * Returns the alpha stops of a gradient in time order. Only keys with derived tangents form
	 * stops; GetChannelKeys reads any other gradient.
	 * @param Gradient The gradient to read.
	 * @return The alpha stops. Empty means alpha is unkeyed and the gradient is fully opaque.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveAtlasToolset")
	static TArray<FAlphaGradientStop> GetAlphaStops(UCurveLinearColor* Gradient);

	/**
	 * Replaces the alpha stops of a gradient, leaving its color keys untouched.
	 * @param Gradient The gradient to modify.
	 * @param Stops The stops to set, ordered by strictly increasing time. Empty clears all alpha
	 *        keys, leaving the gradient fully opaque.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static void SetAlphaStops(UCurveLinearColor* Gradient, const TArray<FAlphaGradientStop>& Stops);

	/**
	 * Returns the raw keys of one channel of a gradient, including tangents.
	 * @param Gradient The gradient to read.
	 * @param Channel The channel to read.
	 * @return The channel's keys in time order.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveAtlasToolset")
	static TArray<FRichCurveKey> GetChannelKeys(UCurveLinearColor* Gradient, EColorCurveChannel Channel);

	/**
	 * Replaces the raw keys of one channel of a gradient, leaving the other channels untouched.
	 * Tangents of keys set to an automatic tangent mode are recomputed; authored tangents are kept.
	 * @param Gradient The gradient to modify.
	 * @param Channel The channel to modify.
	 * @param Keys The keys to set, ordered by strictly increasing time.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveAtlasToolset")
	static void SetChannelKeys(
		UCurveLinearColor* Gradient, EColorCurveChannel Channel, const TArray<FRichCurveKey>& Keys);

	/**
	 * Evaluates a gradient with the asset's hue, saturation, brightness, vibrance and alpha-range
	 * adjustments applied, so the result can differ from the keyed values.
	 * @param Gradient The gradient to sample.
	 * @param Time Position along the gradient; atlas rows bake the range 0 to 1.
	 * @return The color at that position. Times outside the keyed range hold the nearest key, and
	 *         RGB may exceed 1 for gradients keyed above 1.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveAtlasToolset")
	static FLinearColor SampleGradient(UCurveLinearColor* Gradient, float Time);
};
