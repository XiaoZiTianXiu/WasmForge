// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Math/Vector.h"
#include "NiagaraRendererReadback.h"

#include "NiagaraBakerFunctionLibrary.generated.h"

class UNiagaraBakerOutput;
class UNiagaraBakerSettings;
class UNiagaraComponent;
class UNiagaraSystem;
class UStaticMesh;

/**
 * Where the preview camera sits relative to the simulation it is framing.
 * These exist so callers never have to reason about the baker's orbit rotator, whose orbit axis is
 * the rotator's Z, making Roll read as elevation and Pitch as screen roll.
 */
UENUM(BlueprintType)
enum class ENiagaraSystemPreviewView : uint8
{
	/** Level with the bounds centre, world up on screen up. */
	Side,
	/** Raised thirty degrees and swung forty five degrees off Side. */
	ThreeQuarter,
	/** Looking straight down, world +X on screen up. */
	Top,
	/** Looking straight up, world +X on screen up. */
	Bottom,
	/** Level with the bounds centre, looking along -X from in front, world up on screen up. */
	Front,
	/** Level with the bounds centre, looking along +X from behind, world up on screen up. */
	Back,
};

/**
 * How a preview is framed and exposed. Defaults reproduce the behaviour of the view-only entry point, so a caller
 * only sets what it needs to move.
 */
USTRUCT(BlueprintType)
struct FNiagaraPreviewOptions
{
	GENERATED_BODY()

	/** First simulation age to capture, in seconds from spawn. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	float StartSeconds = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	float EndSeconds = 2.0f;

	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	int32 NumFrames = 8;

	/** Width and height of each frame in pixels. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	int32 FrameSize = 256;

	/** Used only when ViewDirection is zero. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	ENiagaraSystemPreviewView View = ENiagaraSystemPreviewView::ThreeQuarter;

	/** World-space direction the camera looks along. Zero defers to View. Need not be normalised. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	FVector ViewDirection = FVector::ZeroVector;

	/** World-space direction to put at the top of frame. Zero picks world up, or world +X when looking straight up or down. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	FVector ScreenUp = FVector::ZeroVector;

	/** Horizontal field of view in degrees. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	float FOVDegrees = 50.0f;

	/** Fraction of the half-frame the bounds are fitted to. Below 1 leaves a margin; above 1 crops. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	float FrameFill = 0.85f;

	/**
	 * Exposure and background are deliberately absent. The capture pins auto-exposure, so brightness is already
	 * comparable between runs, but neither an exposure offset nor a background colour reaches this path: the scene
	 * capture composites over its own black and ignores both a post process volume in the preview world and
	 * post process settings on the capture component. Frames are therefore always fixed-exposure on black.
	 */

	/** Where to write the frames and contact sheet. Empty uses a temporary directory under Saved. */
	UPROPERTY(BlueprintReadWrite, Category = "Niagara Baker")
	FString OutputDirectory;
};

/** One rendered frame of a preview sequence, and the statistics needed to judge it without opening the image. */
USTRUCT(BlueprintType)
struct FNiagaraPreviewFrame
{
	GENERATED_BODY()

	/** Simulation age this frame was captured at, in seconds from spawn. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	float TimeSeconds = 0.0f;

	/** Absolute path of the PNG written for this frame. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	FString ImagePath;

	/**
	 * Fraction of the frame brighter than the background, 0-1.
	 * Near zero means nothing was visible, which covers spawning nothing at this age, emitting black, and
	 * having no enabled renderer. It does not tell those apart.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	float Coverage = 0.0f;

	/** Mean brightness over the whole frame, 0-1. Rises with both a larger and a brighter effect. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	float MeanLuminance = 0.0f;

	/**
	 * Pixel bounding box of everything counted by Coverage, Min inclusive and Max exclusive.
	 * A box against the frame edge means the effect is clipped; an empty box means nothing was visible.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	FIntRect LitBounds;
};

/**
 * How much of one streaming asset was actually resident when the frames were captured.
 *
 * A capture taken before an asset has streamed in renders its coarsest level, which reads as a blurred texture or a
 * crude mesh and silently misrepresents the effect. The preview forces residency and waits, so these should come
 * back complete; they are reported rather than assumed so a soft-looking frame can be told apart from a soft effect.
 */
USTRUCT(BlueprintType)
struct FNiagaraPreviewAssetResidency
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	FString AssetName;

	/** Mips for a texture, LODs for a mesh. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	int32 ResidentLevels = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	int32 TotalLevels = 0;

	/** False when the asset is not streamed at all, in which case the levels above carry no meaning. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	bool bSupportsStreaming = false;
};

/** Frames from one preview, plus what the camera was framed to. */
USTRUCT(BlueprintType)
struct FNiagaraPreviewSequence
{
	GENERATED_BODY()

	/** True when every requested frame was captured and written to disk. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	bool bSucceeded = false;

	/**
	 * Absolute path of the contact sheet, which is every frame tiled into one image in time order, left to
	 * right then top to bottom. Look at this first; the individual frames are only worth opening to see detail.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	FString SheetImagePath;

	/** Columns and rows the contact sheet was tiled into, so a tile can be mapped back to a frame index. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	FIntPoint SheetGrid = FIntPoint::ZeroValue;

	/** One entry per captured frame, in time order. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	TArray<FNiagaraPreviewFrame> Frames;

	/** Centre of the simulation bounds the camera was framed to, in world centimetres. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	FVector BoundsOrigin = FVector::ZeroVector;

	/** Half-extents of those bounds, which is the quickest way to check an effect's scale. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	FVector BoundsExtent = FVector::ZeroVector;

	/** One entry per streaming asset the frames were drawn with, so soft output can be attributed or ruled out. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	TArray<FNiagaraPreviewAssetResidency> AssetResidency;

	/** Non-fatal adjustments, such as framing a system whose bounds came back degenerate. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	TArray<FString> Warnings;

	/** Why the preview failed; empty on success. */
	UPROPERTY(BlueprintReadOnly, Category = "Niagara Baker")
	TArray<FString> Errors;
};

UCLASS(MinimalAPI)
class UNiagaraBakerFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Niagara Baker", meta = (Keywords = "Niagara Baker", WorldContext = "WorldContextObject", UnsafeDuringActorConstruction = "true"))
	static void CaptureNiagaraToStaticMesh(UNiagaraComponent* ComponentToCapture, UStaticMesh* StaticMeshOutput, FNiagaraRendererReadbackParameters ReadbackParameters = FNiagaraRendererReadbackParameters());

	/**
	Runs the baker over the system, generating every output in its baker settings.
	Returns false if anything failed, with the reason in OutErrors.
	*/
	UFUNCTION(BlueprintCallable, Category = "Niagara Baker", meta = (Keywords = "Niagara Baker Bake"))
	static bool BakeNiagaraSystem(UNiagaraSystem* NiagaraSystem, TArray<FString>& OutErrors, TArray<FString>& OutWarnings);

	/** Baker settings for the system, creating the default set if it has none.  Configure these before calling BakeNiagaraSystem. */
	UFUNCTION(BlueprintCallable, Category = "Niagara Baker", meta = (Keywords = "Niagara Baker Settings"))
	static UNiagaraBakerSettings* GetNiagaraBakerSettings(UNiagaraSystem* NiagaraSystem);

	/** Appends an output of the given class, i.e. NiagaraBakerOutputTexture2D, and returns it so the caller can configure it. */
	UFUNCTION(BlueprintCallable, Category = "Niagara Baker", meta = (Keywords = "Niagara Baker Output", DeterminesOutputType = "OutputClass"))
	static UNiagaraBakerOutput* AddNiagaraBakerOutput(UNiagaraSystem* NiagaraSystem, TSubclassOf<UNiagaraBakerOutput> OutputClass);

	/**
	Renders a system over a window of simulation time and writes the frames to disk as PNGs, along with a
	contact sheet of all of them tiled into one image.

	Needs no baker outputs configured and modifies neither the system nor its baker settings.

	The camera is framed from the bounds the simulation reaches across the window, so framing changes with the
	window requested. Frames are tone mapped LDR over black, so an additive effect that reads as a faint haze
	in the viewport can saturate to white here; judge shape and motion from these, not exposure.

	Emitters without Determinism set re-seed on every call, so two runs of the same system differ and the
	framing pass can disagree with the particles that end up rendered. Do not diff frames across runs.

	@param StartSeconds		Simulation age of the first frame, in seconds from spawn.
	@param NumFrames		Spaced evenly across the window, including both ends. At most 32.
	@param FrameSize		Square, in pixels. At most 1024.
	@param OutputDirectory	Defaults to Saved/NiagaraPreview/<SystemName>, which previous frames are cleared
							from. A directory you supply is only written to.
	*/
	UFUNCTION(BlueprintCallable, Category = "Niagara Baker", meta = (Keywords = "Niagara Baker Preview Sequence Render"))
	static FNiagaraPreviewSequence PreviewNiagaraSystem(UNiagaraSystem* NiagaraSystem, float StartSeconds = 0.0f, float EndSeconds = 4.0f, int32 NumFrames = 8, ENiagaraSystemPreviewView View = ENiagaraSystemPreviewView::ThreeQuarter, int32 FrameSize = 256, const FString& OutputDirectory = TEXT(""));

	/**
	As PreviewNiagaraSystem, but with the camera and framing given explicitly. Use this when a fixed view will not
	frame the effect, or when the default field of view and margin crop or shrink it.
	*/
	UFUNCTION(BlueprintCallable, Category = "Niagara Baker", meta = (Keywords = "Niagara Baker Preview Sequence Render Camera"))
	static FNiagaraPreviewSequence PreviewNiagaraSystemWithOptions(UNiagaraSystem* NiagaraSystem, const FNiagaraPreviewOptions& Options);
};
