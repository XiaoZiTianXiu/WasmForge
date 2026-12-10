// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingSubsystem.h"

#include "MetaHumanAnimatorScriptingIdentityInternal.h"
#include "MetaHumanAnimatorScriptingIdentityAsyncResult.h"
#include "MetaHumanAnimatorScriptingUtils.h"

#include "Algo/AnyOf.h"
#include "AssetCompilingManager.h"
#include "AssetToolsModule.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "CaptureData.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ContentStreaming.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LandmarkConfigIdentityHelper.h"
#include "MetaHumanContourData.h"
#include "MetaHumanContourDataVersion.h"
#include "MetaHumanCurveDataController.h"
#include "MetaHumanEditorViewportClient.h"
#include "MetaHumanIdentity.h"
#include "MetaHumanIdentityAutoRigTypes.h"
#include "ObjectTools.h"
#include "ImageCore.h"
#include "FrameTrackingContourData.h"
#include "MetaHumanIdentityErrorCode.h"
#include "MetaHumanIdentityParts.h"
#include "MetaHumanIdentityPose.h"
#include "MetaHumanIdentityPromotedFrames.h"
#include "MetaHumanSupportedRHI.h"
#include "MetaHumanViewportSettings.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "PreviewScene.h"
#include "PromotedFrameUtils.h"
#include "RenderUtils.h"
#include "ScopedTransaction.h"
#include "ShaderCompiler.h"
#include "ShowFlags.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "MetaHumanAnimatorScriptingIdentityTools"

namespace UE::MetaHumanAnimatorScripting::Private
{

/**
 * Runs the identity's frame tracking pipeline to completion inside the calling scope, then restores the identity's
 * normal asynchronous behaviour.
 *
 * Blocking mode selects EPipelineMode::PushSyncNodes, which makes the pipeline process run via StartSynchronousTask on
 * the calling thread, and makes the pipeline broadcast its frame and process completion delegates inline rather than
 * deferring them to the editor's next-tick message queue. That is what allows the tracked contour data to be read
 * immediately after the call returns.
 *
 * One cost is accepted deliberately: the tracker runs on the game thread, so the editor is unresponsive for the duration.
 * The outcome is broadcast through UMetaHumanIdentity::OnFrameTrackingFinishedDelegate, also from inside this scope.
 *
 * The flag is restored because it is in-memory state on the shared identity, and the identity editor's own tracking
 * path depends on it being false to keep its asynchronous progress reporting.
 */
class FScopedBlockingTracking
{
public:
	explicit FScopedBlockingTracking(UMetaHumanIdentity* InIdentity)
		: Identity(InIdentity)
	{
		Identity->SetBlockingProcessing(true);
	}

	~FScopedBlockingTracking()
	{
		Identity->SetBlockingProcessing(false);
	}

	FScopedBlockingTracking(const FScopedBlockingTracking& InOther) = delete;
	FScopedBlockingTracking& operator=(const FScopedBlockingTracking& InOther) = delete;

private:
	UMetaHumanIdentity* Identity = nullptr;
};

/** Returns the package path the new assets should be created in, derived from the supplied source asset. */
static FString ResolveDestinationPackagePath(const UObject* InSourceAsset)
{
	if (IsValid(InSourceAsset) && InSourceAsset->GetOutermost() != nullptr)
	{
		const FString SourcePackagePath = FPackageName::GetLongPackagePath(InSourceAsset->GetOutermost()->GetName());
		if (FPackageName::IsValidLongPackageName(SourcePackagePath / TEXT("Probe"), false))
		{
			return SourcePackagePath;
		}
	}

	return FString();
}

/** True when nothing already occupies the destination, checking both saved packages and packages only in memory. */
static bool IsAssetDestinationAvailable(const FString& InPackagePath, const FString& InAssetName)
{
	const FString PackageName = InPackagePath / InAssetName;
	return !FPackageName::DoesPackageExist(PackageName) && FindPackage(nullptr, *PackageName) == nullptr;
}

/**
 * Resolve the destination for the assets a creation verb is about to make.
 *
 * An empty parameter means the caller stated no preference, so a value is derived from the source asset. A supplied value
 * is an assertion about where the asset must land, so it is validated and reported rather than quietly repaired: creating
 * the asset somewhere other than the place the caller named would make the path we report back a lie.
 *
 * bOutNameIsExplicit records which collision policy the caller has earned - the difference between "put it exactly here"
 * and "pick somewhere sensible".
 */
static bool ResolveAssetDestination(const FString& InPackagePath, const FString& InAssetName, const UObject* InSourceAsset,
	FString& OutPackagePath, FString& OutAssetName, bool& bOutNameIsExplicit, FString& OutError)
{
	OutPackagePath = InPackagePath.TrimStartAndEnd();
	if (OutPackagePath.IsEmpty())
	{
		OutPackagePath = ResolveDestinationPackagePath(InSourceAsset);
		if (OutPackagePath.IsEmpty())
		{
			OutError = MakeIdentityError(TEXT("InvalidParams:PackagePath"),
				TEXT("The source asset has no valid content folder, so no identity can be created beside it."),
				TEXT("Pass a mounted content folder such as /Game/MetaHumans, or ask the user which folder they want; do not guess one."));
			return false;
		}
	}
	else
	{
		// A trailing slash is tolerated because composing a folder path naturally produces one. Everything else that fails
		// validation is reported, so a typo cannot silently redirect the asset to an unexpected folder.
		OutPackagePath.RemoveFromEnd(TEXT("/"));

		if (!FPackageName::IsValidLongPackageName(OutPackagePath / TEXT("Probe"), false))
		{
			OutError = MakeIdentityError(TEXT("InvalidParams:PackagePath"),
				FString::Printf(TEXT("'%s' is not a valid content folder, so no asset can be created there."), *OutPackagePath),
				TEXT("Pass a mounted content folder such as /Game/MetaHumans, or leave PackagePath empty to create the asset beside its source. Ask the user which folder they want; do not guess one."));
			return false;
		}

		if (!UToolsetLibrary::ValidateAssetPath(OutPackagePath))
		{
			OutError = MakeIdentityError(TEXT("InvalidParams:PackagePath"),
				FString::Printf(TEXT("'%s' is outside this project's valid asset roots."), *OutPackagePath),
				TEXT("Pass a mounted content folder such as /Game/MetaHumans, or leave PackagePath empty to create the asset beside its source."));
			return false;
		}
	}

	OutAssetName = InAssetName.TrimStartAndEnd();
	bOutNameIsExplicit = !OutAssetName.IsEmpty();
	if (!bOutNameIsExplicit)
	{
		OutAssetName = TEXT("ID_") + (IsValid(InSourceAsset) ? InSourceAsset->GetName() : TEXT("Identity"));
	}

	// Both checks: the composed path alone accepts a name with slashes, which AssetTools then rejects with a modal dialog.
	if (!FName::IsValidXName(OutAssetName, FString(INVALID_OBJECTNAME_CHARACTERS)) || !FPackageName::IsValidLongPackageName(OutPackagePath / OutAssetName, false))
	{
		OutError = MakeIdentityError(TEXT("InvalidParams:AssetName"),
			FString::Printf(TEXT("'%s' is not a usable asset name in folder '%s'."), *OutAssetName, *OutPackagePath),
			TEXT("Pass a plain asset name with no slashes or punctuation, such as Hero_Identity, or leave AssetName empty to have one derived from the source asset."));
		return false;
	}

	return true;
}

/**
 * Create an asset, applying the collision policy the caller earned.
 *
 * An explicitly named asset must land on exactly that name or fail, because the caller asserted the name and will report
 * it onward. A derived name carries no such assertion, so a numeric suffix is added instead of failing, which keeps
 * repeated creation from one source non-destructive.
 *
 * OutFinalAssetName receives the name actually used. Companion assets derive their names from it rather than from the
 * requested name, so a suffixed identity keeps its companion in step.
 */
static UObject* CreateAssetForDestination(const FString& InPackagePath, const FString& InAssetName, bool bInNameIsExplicit,
	UClass* InClass, FString& OutAssetPath, FString& OutFinalAssetName, FString& OutError)
{
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();

	OutFinalAssetName = InAssetName;
	if (bInNameIsExplicit)
	{
		if (!IsAssetDestinationAvailable(InPackagePath, InAssetName))
		{
			OutError = MakeIdentityError(TEXT("InvalidParams:AssetNameInUse"),
				FString::Printf(TEXT("An asset already exists at '%s', and a name you supply is used exactly or not at all."), *(InPackagePath / InAssetName)),
				TEXT("Ask the user for a different AssetName or PackagePath. If they meant to keep working on the identity that is already there, pass that identity to the next pipeline verb instead of creating a new one."));
			return nullptr;
		}
	}
	else
	{
		FString UnusedPackageName;
		AssetTools.CreateUniqueAssetName(InPackagePath / InAssetName, FString(), UnusedPackageName, OutFinalAssetName);
	}

	UObject* CreatedAsset = AssetTools.CreateAsset(OutFinalAssetName, InPackagePath, InClass, nullptr);
	if (IsValid(CreatedAsset))
	{
		OutAssetPath = InPackagePath / (OutFinalAssetName + FString(TEXT(".")) + OutFinalAssetName);
	}

	return CreatedAsset;
}

/**
 * Delete the assets a failed creation left behind.
 *
 * Rollback matters because an explicitly named asset is refused when its destination is occupied. Without it, a create
 * that failed halfway would leave debris holding the very name the caller chose, and every retry with that name would
 * then fail against our own leftovers instead of succeeding.
 *
 * The unchecked variant is deliberate: this runs inside a tool call with no user present to answer a confirmation dialog.
 */
static void DiscardPartiallyCreatedAssets(const TArray<UObject*>& InAssets)
{
	TArray<UObject*> AssetsToDelete = InAssets;
	AssetsToDelete.RemoveAll([](const UObject* Asset) { return !IsValid(Asset); });

	if (!AssetsToDelete.IsEmpty())
	{
		ObjectTools::DeleteObjectsUnchecked(AssetsToDelete);
	}
}

/** Color for tracked curves, chosen for contrast against skin, hair and background in footage. */
static const FColor TrackedCurveColor = FColor(0, 255, 0, 255);

/** Color for the individual tracked points along a curve, distinct from the connecting line so spacing stays legible. */
static const FColor TrackedPointColor = FColor(255, 255, 0, 255);

/** Color for a curve that collapsed to a single point, distinct from the curve color so a defective track stands out. */
static const FColor CollapsedCurveColor = FColor(255, 0, 255, 255);

/** Write one pixel, discarding out-of-bounds coordinates so callers need no clipping of their own. */
static void PlotOverlayPixel(TArrayView64<FColor> InPixels, FIntPoint InSize, int32 InX, int32 InY, const FColor& InColor)
{
	if (InX >= 0 && InX < InSize.X && InY >= 0 && InY < InSize.Y)
	{
		InPixels[static_cast<int64>(InY) * InSize.X + InX] = InColor;
	}
}

/**
 * The tracked curves the overlay draws, which are the dense facial curves the footage tracker produces.
 *
 * This is an allow-list rather than a rule such as "every key beginning with crv_", because the contour map is a flat
 * namespace holding more than these curves. It also carries the single-point pt_ landmarks, and when the sparse tracker
 * ran it carries a parallel crv_sparse_ set of the same anatomy. Drawing everything buries the curves that actually
 * drive the solve. Naming the wanted curves means an unrelated addition to the tracker's output cannot silently appear
 * in the overlay; the cost is that a genuinely new curve must be added here to be drawn.
 */
static const TSet<FString>& GetOverlayCurveNames()
{
	static const TSet<FString> CurveNames = {
		TEXT("crv_brow_upper_l"),       TEXT("crv_brow_upper_r"),
		TEXT("crv_brow_lower_l"),       TEXT("crv_brow_lower_r"),
		TEXT("crv_brow_intermediate_l"), TEXT("crv_brow_intermediate_r"),
		TEXT("crv_eyelid_upper_l"),     TEXT("crv_eyelid_upper_r"),
		TEXT("crv_eyelid_lower_l"),     TEXT("crv_eyelid_lower_r"),
		TEXT("crv_iris_l"),             TEXT("crv_iris_r"),
		TEXT("crv_lip_upper_outer_l"),  TEXT("crv_lip_upper_outer_r"),
		TEXT("crv_lip_upper_inner_l"),  TEXT("crv_lip_upper_inner_r"),
		TEXT("crv_lip_philtrum_l"),     TEXT("crv_lip_philtrum_r"),
		TEXT("crv_lip_lower_outer_l"),  TEXT("crv_lip_lower_outer_r"),
		TEXT("crv_lip_lower_inner_l"),  TEXT("crv_lip_lower_inner_r"),
		TEXT("crv_nose_l"),             TEXT("crv_nose_r"),
		TEXT("crv_nasolabial_l"),       TEXT("crv_nasolabial_r"),
		TEXT("crv_chin_l"),             TEXT("crv_chin_r")
	};

	return CurveNames;
}

/** Draw a filled square centered on a point, so a curve that collapsed to a single point stays visible. */
static void PlotOverlayMarker(TArrayView64<FColor> InPixels, FIntPoint InSize, const FVector2D& InPoint, int32 InRadius, const FColor& InColor)
{
	const int32 CenterX = FMath::RoundToInt(InPoint.X);
	const int32 CenterY = FMath::RoundToInt(InPoint.Y);

	for (int32 OffsetY = -InRadius; OffsetY <= InRadius; ++OffsetY)
	{
		for (int32 OffsetX = -InRadius; OffsetX <= InRadius; ++OffsetX)
		{
			PlotOverlayPixel(InPixels, InSize, CenterX + OffsetX, CenterY + OffsetY, InColor);
		}
	}
}

/** Draw a straight segment between two tracked points using integer Bresenham stepping. */
static void PlotOverlayLine(TArrayView64<FColor> InPixels, FIntPoint InSize, const FVector2D& InStart, const FVector2D& InEnd, const FColor& InColor)
{
	int32 X = FMath::RoundToInt(InStart.X);
	int32 Y = FMath::RoundToInt(InStart.Y);
	const int32 EndX = FMath::RoundToInt(InEnd.X);
	const int32 EndY = FMath::RoundToInt(InEnd.Y);

	const int32 StepX = (X < EndX) ? 1 : -1;
	const int32 StepY = (Y < EndY) ? 1 : -1;
	const int32 DeltaX = FMath::Abs(EndX - X);
	const int32 DeltaY = -FMath::Abs(EndY - Y);
	int32 Error = DeltaX + DeltaY;

	for (;;)
	{
		PlotOverlayPixel(InPixels, InSize, X, Y, InColor);

		if (X == EndX && Y == EndY)
		{
			break;
		}

		const int32 DoubledError = 2 * Error;
		if (DoubledError >= DeltaY)
		{
			Error += DeltaY;
			X += StepX;
		}

		if (DoubledError <= DeltaX)
		{
			Error += DeltaX;
			Y += StepY;
		}
	}
}

/**
 * Render the tracked contours over the frame that was tracked, and encode the result for the model to look at.
 *
 * The contour points are expressed in the pixel space of the exact buffer handed to StartFrameTrackingPipeline, so they
 * map onto InImageSamples one to one and need no aspect-ratio reconciliation. The identity editor's viewport does need
 * that reconciliation, but only because it displays the frame at a different aspect than the one it tracked; nothing
 * here draws to a viewport, so copying that math would be wrong.
 *
 * Any downscale for payload size is applied to the points as well, and the contours are drawn after the resize rather
 * than before, so markers stay crisp and a constant size instead of being blurred out by the resample filter.
 */
static bool BuildTrackedPointOverlay(const TArray<FColor>& InImageSamples, FIntPoint InImageSize,
	const FFrameTrackingContourData& InContourData, const FMetaHumanIdentityFrameTrackingOptions& InOptions,
	FToolsetImage& OutOverlay, FString& OutReason)
{
	const int64 RequiredSamples = static_cast<int64>(InImageSize.X) * InImageSize.Y;
	if (InImageSize.X <= 0 || InImageSize.Y <= 0 || InImageSamples.Num() < RequiredSamples)
	{
		OutReason = TEXT("The tracked frame image was not available in full, so no overlay could be rendered.");
		return false;
	}

	if (InOptions.MaxOverlayPixels <= 0)
	{
		OutReason = TEXT("MaxOverlayPixels must be positive. The frame is promoted and tracked, but cannot be promoted again for an overlay; for the next frames, pass {} for the default of 2073600, which is 1920x1080.");
		return false;
	}

	// Clamped to one because upscaling would invent detail and cost payload without adding information.
	const double Scale = FMath::Min(1.0, FMath::Sqrt(static_cast<double>(InOptions.MaxOverlayPixels) / static_cast<double>(RequiredSamples)));
	const FIntPoint OverlaySize(
		FMath::Max(1, FMath::FloorToInt(InImageSize.X * Scale)),
		FMath::Max(1, FMath::FloorToInt(InImageSize.Y * Scale)));

	const FImageView SourceView(const_cast<FColor*>(InImageSamples.GetData()), InImageSize.X, InImageSize.Y, ERawImageFormat::BGRA8);

	FImage OverlayImage;
	if (OverlaySize == InImageSize)
	{
		// Resampling at 1:1 would soften the frame for no benefit, so the common in-budget case is a straight copy.
		OverlayImage.Init(InImageSize.X, InImageSize.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		FMemory::Memcpy(OverlayImage.RawData.GetData(), InImageSamples.GetData(), sizeof(FColor) * RequiredSamples);
	}
	else
	{
		FImageCore::ResizeTo(SourceView, OverlayImage, OverlaySize.X, OverlaySize.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}

	TArrayView64<FColor> OverlayPixels = OverlayImage.AsBGRA8();

	// Markers track the overlay scale so they stay proportionate, with a floor of one pixel so a marker cannot vanish
	// entirely on a heavily downscaled overlay.
	const int32 MarkerRadius = FMath::Max(1, FMath::RoundToInt(2.0 * Scale));

	// Deliberately not scaled, and deliberately smaller than MarkerRadius. A 3x3 dot is the smallest legible mark at any
	// overlay size, and the lip curves carry over two hundred points each: anything larger merges them into a solid band
	// that hides the very curve shape the points are drawn to reveal.
	const int32 PointRadius = 1;

	const TSet<FString>& CurveNames = GetOverlayCurveNames();
	int32 DrawnCurveCount = 0;

	for (const TPair<FString, FTrackingContour>& Contour : InContourData.TrackingContours)
	{
		if (!CurveNames.Contains(Contour.Key))
		{
			continue;
		}

		const TArray<FVector2D>& DensePoints = Contour.Value.DensePoints;
		if (DensePoints.IsEmpty())
		{
			continue;
		}

		++DrawnCurveCount;

		// A drawn curve always carries many points, so this is a defective track rather than a normal case. Drawing a
		// marker keeps the failure visible; the line loop below would render a single point as nothing at all.
		if (DensePoints.Num() == 1)
		{
			PlotOverlayMarker(OverlayPixels, OverlaySize, DensePoints[0] * Scale, MarkerRadius, CollapsedCurveColor);
			continue;
		}

		// Dense points are ordered along their curve, so joining consecutive points reproduces the curve the solver will
		// use. The line alone establishes the shape; loose dots alone would not.
		for (int32 PointIndex = 1; PointIndex < DensePoints.Num(); ++PointIndex)
		{
			PlotOverlayLine(OverlayPixels, OverlaySize, DensePoints[PointIndex - 1] * Scale, DensePoints[PointIndex] * Scale, TrackedCurveColor);
		}

		// Drawn after the line, and therefore over it, because the points are what the solver actually consumes. Their
		// spacing is the signal for a track that has slipped or bunched up, which a smooth connecting line conceals.
		for (const FVector2D& DensePoint : DensePoints)
		{
			PlotOverlayMarker(OverlayPixels, OverlaySize, DensePoint * Scale, PointRadius, TrackedPointColor);
		}
	}

	// An unannotated frame would read as a face with nothing detected, so no overlay is returned rather than a misleading
	// one. The realistic cause is a tracker whose contours are named differently from the drawn set, such as the sparse
	// tracker, in which case the track itself is fine and only the overlay cannot represent it.
	if (DrawnCurveCount == 0)
	{
		OutReason = FString::Printf(
			TEXT("Tracking produced %d contours, but none of them are curves this overlay draws, so the frame would be returned with no annotation. The promoted frame and its tracking result are unaffected."),
			InContourData.TrackingContours.Num());
		return false;
	}

	const FImageView OverlayView(OverlayImage.RawData.GetData(), OverlaySize.X, OverlaySize.Y, ERawImageFormat::BGRA8);
	if (!OutOverlay.SetFromImageView(OverlayView, true))
	{
		OutReason = TEXT("The overlay image could not be encoded.");
		return false;
	}

	// Checked after encoding because the encoded size cannot be predicted from the pixel count. The measure is the base64
	// payload length, since that is what actually ships to the model. A truncated or silently shrunken image is never
	// returned: the caller is told to lower MaxOverlayPixels instead.
	if (OutOverlay.Data.Len() > InOptions.MaxOverlayEncodedBytes)
	{
		OutReason = FString::Printf(
			TEXT("The encoded overlay is %d bytes, which exceeds MaxOverlayEncodedBytes of %d. The frame is promoted and tracked, but cannot be promoted again for an overlay; lower MaxOverlayPixels for the next frames."),
			OutOverlay.Data.Len(), InOptions.MaxOverlayEncodedBytes);
		OutOverlay = FToolsetImage();
		return false;
	}

	return true;
}


/**
 * Resolve the Face component every identity mutation verb operates on.
 *
 * Returns nullptr and fills OutError with a classified error when the identity cannot be used, so all the verbs reject
 * the same bad input in the same words.
 */
static UMetaHumanIdentityFace* ResolveFaceForMutation(UMetaHumanIdentity* InIdentity, FString& OutError)
{
	if (!IsValid(InIdentity))
	{
		OutError = MakeIdentityError(TEXT("InvalidParams:Identity"),
			TEXT("No MetaHuman Identity was supplied, or the supplied asset could not be resolved."),
			TEXT("Ask the user which MetaHuman Identity asset to act on; do not guess a path."));
		return nullptr;
	}
	const FString AccessError = GetAssetAccessError(InIdentity, true);
	if (!AccessError.IsEmpty())
	{
		OutError = MakeIdentityError(TEXT("InvalidParams:Identity"), AccessError,
			TEXT("Use an Identity the user can edit, or ask the user which Identity to use."));
		return nullptr;
	}

	UMetaHumanIdentityFace* Face = InIdentity->FindPartOfClass<UMetaHumanIdentityFace>();
	if (Face == nullptr)
	{
		OutError = MakeIdentityError(TEXT("InvalidState:NoFacePart"),
			FString::Printf(TEXT("The identity '%s' has no Face component, so no pipeline stage can run on it."), *InIdentity->GetName()),
			TEXT("Create the identity with CreateIdentityFromFootage or CreateIdentityFromMesh, which add the Face component."));
		return nullptr;
	}

	return Face;
}



/**
 * Fit the teeth and classify the outcome for the explicit FitIdentityTeeth verb.
 *
 * Returns true when the final DNA was produced.
 */
/** The [InvalidState:CannotFitTeeth] error for a Face whose teeth cannot be fitted, naming the first missing precondition. */
static FString MakeCannotFitTeethError(const UMetaHumanIdentityFace* InFace)
{
	FString Condition;
	FString Recovery;
	GetCannotFitTeethReason(InFace, Condition, Recovery);
	return MakeIdentityError(TEXT("InvalidState:CannotFitTeeth"), Condition, Recovery);
}
static bool TryFitTeeth(UMetaHumanIdentityFace* InFace, FString& OutError, FString& OutWarning)
{
	const EIdentityErrorCode TeethError = InFace->FitTeeth();
	if (!IsIdentityStepFailure(TeethError))
	{
		OutWarning = MakeIdentityStepWarning(TEXT("Teeth fitting"), TeethError);
		return true;
	}

	// The label stays a fixed string and the engine's code name goes in the condition. Building the label from the enum
	// would make every future enumerator a new, undocumented error label in this toolset's contract.
	OutError = MakeIdentityError(TEXT("TeethFitFailed"),
		FString::Printf(TEXT("Teeth fitting failed with code '%s', so the final DNA including teeth was not produced."), *GetIdentityErrorCodeName(TeethError)),
		TEXT("Check that the teeth pose has depth data covering the teeth region and that its teeth marker curves are tracked, then retry."));
	return false;
}

/**
 * Create the Face component and a pose of the requested type, then assign the pose's source data.
 *
 * This is the dialog-free equivalent of the editor's add-components-from-asset path: it keeps the asset creation,
 * validation, Modify calls, part and pose construction, and capture-data assignment, and drops the Slate picker,
 * preview tree, selection, focus, and error dialogs. No transaction is opened, because a tool call is atomic at the
 * result level rather than at the editor-undo level; Modify is still called so the asset is marked dirty.
 */
static bool AddFaceAndPose(UMetaHumanIdentity* InIdentity, UCaptureData* InCaptureData, EIdentityPoseType InPoseType, FString& OutFailureCondition)
{
	InIdentity->Modify();

	UMetaHumanIdentityFace* FacePart = Cast<UMetaHumanIdentityFace>(InIdentity->GetOrCreatePartOfClass(UMetaHumanIdentityFace::StaticClass()));
	if (FacePart == nullptr)
	{
		OutFailureCondition = TEXT("The Face component could not be created on the new identity.");
		return false;
	}

	if (!InIdentity->CanAddPoseOfClass(UMetaHumanIdentityPose::StaticClass(), InPoseType))
	{
		OutFailureCondition = FString::Printf(TEXT("A %s pose cannot be added to this identity."), *UMetaHumanIdentityPose::PoseTypeAsString(InPoseType));
		return false;
	}

	FacePart->Modify();

	UMetaHumanIdentityPose* NewPose = NewObject<UMetaHumanIdentityPose>(FacePart, UMetaHumanIdentityPose::StaticClass(), NAME_None, RF_Transactional);
	FacePart->AddPoseOfType(InPoseType, NewPose);

	NewPose->SetCaptureData(InCaptureData);

	// Eye fitting is only meaningful for footage, which is the only source that supplies the required imagery.
	NewPose->bFitEyes = InCaptureData->IsA<UFootageCaptureData>();

	return true;
}

/**
 * Create the bare Identity asset at an already-resolved destination and attach it to the result.
 * Creation is separate from populating the components so asset creation and component population remain independently classified.
 * 
 * Returns the new identity, or nullptr when the operation failed, in which case the result already carries the
 * classified error. The caller completes the result, so a verb that has further work to do can finish it first; the
 * payload must never be edited after completion has been broadcast.
 */
static UMetaHumanIdentity* CreateIdentityAsset(UMetaHumanIdentityMutationAsyncResult* InResult, const FString& InPackagePath,
	const FString& InAssetName, bool bInNameIsExplicit, FString& OutIdentityAssetPath, FString& OutFinalAssetName)
{
	FString CreateError;
	UMetaHumanIdentity* Identity = Cast<UMetaHumanIdentity>(CreateAssetForDestination(InPackagePath, InAssetName, bInNameIsExplicit,
		UMetaHumanIdentity::StaticClass(), OutIdentityAssetPath, OutFinalAssetName, CreateError));
	if (!IsValid(Identity))
	{
		// A classified refusal from the destination check is reported as-is; only an unexplained failure from AssetTools
		// falls back to the generic creation error.
		InResult->Fail(!CreateError.IsEmpty()
			? CreateError
			: MakeIdentityError(TEXT("AssetCreationFailed"),
				FString::Printf(TEXT("A MetaHuman Identity asset could not be created at package path '%s'."), *InPackagePath),
				TEXT("Verify the destination is writable, then retry.")));
		return nullptr;
	}

	InResult->AttachIdentity(Identity);
	return Identity;
}

/**
 * Add the Face component and its poses to a freshly created Identity.
 *
 * InAssetsToDiscardOnFailure is deleted if population fails, so a failed create leaves nothing behind for a later call to
 * collide with. It must include the identity itself and every companion asset the caller created.
 */
static bool PopulateIdentityComponents(UMetaHumanIdentityMutationAsyncResult* InResult, UMetaHumanIdentity* InIdentity,
	UCaptureData* InCaptureData, bool bInAddTeethPose, const TArray<UObject*>& InAssetsToDiscardOnFailure)
{
	FString FailureCondition;
	if (!AddFaceAndPose(InIdentity, InCaptureData, EIdentityPoseType::Neutral, FailureCondition))
	{
		DiscardPartiallyCreatedAssets(InAssetsToDiscardOnFailure);
		InResult->Fail(MakeIdentityError(TEXT("ComponentCreationFailed"), FailureCondition,
			TEXT("Nothing was left behind, so the call can be retried once the cause is addressed.")));
		return false;
	}

	if (bInAddTeethPose && !AddFaceAndPose(InIdentity, InCaptureData, EIdentityPoseType::Teeth, FailureCondition))
	{
		DiscardPartiallyCreatedAssets(InAssetsToDiscardOnFailure);
		InResult->Fail(MakeIdentityError(TEXT("ComponentCreationFailed"), FailureCondition,
			TEXT("The teeth pose could not be created, so nothing was left behind. Retry with bAddTeethPose false, then add the teeth pose in the editor.")));
		return false;
	}

	return true;
}

/** Map a frame validity result onto a classified error, or return an empty string when the frame is usable. */
static FString ClassifyFrameValidity(UMetaHumanIdentityPose::ECurrentFrameValid InValidity, int32 InFrameNumber)
{
	switch (InValidity)
	{
		case UMetaHumanIdentityPose::ECurrentFrameValid::Valid:
			return FString();

		case UMetaHumanIdentityPose::ECurrentFrameValid::Invalid_NoCaptureData:
			return MakeIdentityError(TEXT("InvalidState:NoCaptureData"),
				TEXT("The pose has no valid source data."),
				TEXT("Recreate the identity from footage, then retry."));

		case UMetaHumanIdentityPose::ECurrentFrameValid::Invalid_NoFootage:
			return MakeIdentityError(TEXT("Unsupported:SourceData"),
				TEXT("The pose source does not provide footage frames that can be promoted."),
				TEXT("Use an identity created from verified footage."));

		case UMetaHumanIdentityPose::ECurrentFrameValid::Invalid_NoRGBOrDepth:
			return MakeIdentityError(TEXT("InvalidParams:FrameNumber"),
				FString::Printf(TEXT("Frame %d has no image or depth data."), InFrameNumber),
				TEXT("Ask the user for a frame number that lies inside the captured range."));

		case UMetaHumanIdentityPose::ECurrentFrameValid::Invalid_Excluded:
			return MakeIdentityError(TEXT("InvalidParams:FrameExcluded"),
				FString::Printf(TEXT("Frame %d is excluded from processing."), InFrameNumber),
				TEXT("Ask the user for a frame number that is not excluded."));

		default:
			return MakeIdentityError(TEXT("InvalidParams:FrameNumber"),
				FString::Printf(TEXT("Frame %d cannot be promoted."), InFrameNumber),
				TEXT("Ask the user for a different frame number."));
	}
}

/** Returns the camera view the pose should read frames from, falling back to the footage's first view. */
static FString ResolvePoseCamera(const UMetaHumanIdentityPose* InPose, UFootageCaptureData* InFootage)
{
	if (!InPose->Camera.IsEmpty())
	{
		return InPose->Camera;
	}

	FString Camera;
	TArray<TSharedPtr<FString>> CameraNames;
	UFootageCaptureData::PopulateCameraNames(InFootage, Camera, CameraNames);

	return CameraNames.IsEmpty() ? FString() : *CameraNames[0];
}

static TSubclassOf<UMetaHumanIdentityPart> GetPartClass(EMetaHumanAnimatorIdentityPart InPart)
{
	return InPart == EMetaHumanAnimatorIdentityPart::Body ? TSubclassOf<UMetaHumanIdentityPart>(UMetaHumanIdentityBody::StaticClass()) : TSubclassOf<UMetaHumanIdentityPart>(UMetaHumanIdentityFace::StaticClass());
}

static FString GetPoseName(EIdentityPoseType InPose)
{
	return StaticEnum<EIdentityPoseType>()->GetNameStringByValue(static_cast<int64>(InPose));
}

static UMetaHumanIdentityFace* FindFace(UMetaHumanIdentity* InIdentity)
{
	UMetaHumanIdentityFace* Face = InIdentity->FindPartOfClass<UMetaHumanIdentityFace>();
	if (!Face)
	{
		RaiseError(ErrorCode::NotFound, TEXT("Identity"), FString::Printf(TEXT("Identity '%s' has no Face part. CreateIdentityFromFootage and CreateIdentityFromMesh create Identities with one."), *InIdentity->GetName()));
	}
	return Face;
}

/** The promoted frame a marker function addresses, with markers to work on; raises and returns null otherwise. */
static UMetaHumanIdentityPromotedFrame* FindMarkerFrame(UMetaHumanIdentity* InIdentity, EIdentityPoseType InPose, int32 InFrameIndex, bool bInForWrite)
{
	if (!ValidateAssetArgument(InIdentity, TEXT("Identity"), bInForWrite))
	{
		return nullptr;
	}

	UMetaHumanIdentityFace* Face = FindFace(InIdentity);
	if (!Face)
	{
		return nullptr;
	}

	UMetaHumanIdentityPose* Pose = Face->FindPoseByType(InPose);
	if (!Pose)
	{
		RaiseError(ErrorCode::NotFound, TEXT("Pose"), FString::Printf(TEXT("The Face of Identity '%s' has no %s pose."), *InIdentity->GetName(), *GetPoseName(InPose)));
		return nullptr;
	}

	if (!Pose->PromotedFrames.IsValidIndex(InFrameIndex))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("FrameIndex"), FString::Printf(
			TEXT("The %s pose has %d promoted frames, so there is no frame %d. Pass an index from 0 to %d."),
			*GetPoseName(InPose), Pose->PromotedFrames.Num(), InFrameIndex, Pose->PromotedFrames.Num() - 1));
		return nullptr;
	}

	UMetaHumanIdentityPromotedFrame* Frame = Pose->PromotedFrames[InFrameIndex];
	if (!Frame || !Frame->ContourData || Frame->ContourData->FrameTrackingContourData.TrackingContours.IsEmpty())
	{
		RaiseError(ErrorCode::NotFound, TEXT("FrameIndex"), FString::Printf(
			TEXT("Promoted frame %d of the %s pose has no markers. Track the frame first."), InFrameIndex, *GetPoseName(InPose)));
		return nullptr;
	}
	return Frame;
}

static FTrackingContour* FindCurve(UMetaHumanIdentityPromotedFrame* InFrame, const FString& InCurveName)
{
	FTrackingContour* Curve = InFrame->ContourData->FrameTrackingContourData.TrackingContours.Find(InCurveName);
	if (!Curve)
	{
		RaiseError(ErrorCode::NotFound, TEXT("CurveName"), FString::Printf(TEXT("The frame has no marker curve '%s'. GetMarkerCurves lists them."), *InCurveName));
	}
	return Curve;
}

/** As the Identity editor's markers outliner keeps a key point in step with the curves that start or end at it. */
static void UpdateKeyPointState(TMap<FString, FTrackingContour>& InOutCurves, const FString& InKeyPointName)
{
	FTrackingContour* KeyPoint = InKeyPointName.IsEmpty() ? nullptr : InOutCurves.Find(InKeyPointName);
	if (!KeyPoint)
	{
		return;
	}

	bool bActive = false;
	bool bVisible = false;
	for (const TPair<FString, FTrackingContour>& Curve : InOutCurves)
	{
		if (Curve.Value.StartPointName == InKeyPointName || Curve.Value.EndPointName == InKeyPointName)
		{
			bActive |= Curve.Value.State.bActive;
			bVisible |= Curve.Value.State.bVisible;
		}
	}
	KeyPoint->State.bActive = bActive;
	KeyPoint->State.bVisible = bVisible;
}

/** Lets an open Identity editor redraw the frame's markers. */
static void NotifyMarkersChanged(UMetaHumanIdentityPromotedFrame* InFrame)
{
	if (TSharedPtr<FMetaHumanCurveDataController> Controller = InFrame->GetCurveDataController())
	{
		Controller->TriggerContourUpdate().Broadcast();
	}
}

/**
 * Tracks a promoted frame on its image, then completes InResult with InFrameResult: the frame stays promoted when tracking
 * produced contours and is removed again otherwise. InFrameLabel names the frame in errors, such as "frame 12".
 */
static void TrackPromotedFrameAndComplete(UMetaHumanIdentityFrameAsyncResult* InResult, UMetaHumanIdentity* InIdentity,
	UMetaHumanIdentityPose* InPose, UMetaHumanIdentityPromotedFrame* InPromotedFrame, const TArray<FColor>& InImageSamples,
	FIntPoint InImageSize, const FString& InDepthFramePath, bool bInIsFrontView, const FMetaHumanIdentityFrameTrackingOptions& InOptions,
	FMetaHumanIdentityFrameResult&& InFrameResult, const FString& InFrameLabel, const TCHAR* InRetryRecovery)
{
	FMetaHumanIdentityFrameResult FrameResult = MoveTemp(InFrameResult);
	const int32 PromotedFrameIndex = FrameResult.PromotedFrameIndex;
	FString CapitalizedFrameLabel = InFrameLabel;
	if (!CapitalizedFrameLabel.IsEmpty())
	{
		CapitalizedFrameLabel[0] = FChar::ToUpper(CapitalizedFrameLabel[0]);
	}

	// Tracking is driven to completion here so the whole operation resolves inside this one call. See
	// FScopedBlockingTracking for why the contour data below is readable immediately, and what this costs.
	bool bTrackingSucceeded = true;
	FString TrackingErrorMessage;
	FText TrackingDiagnosticsWarning;
	bool bDepthDiagnosticsUnavailable = false;
	{
		const FDelegateHandle TrackingFinishedHandle = InIdentity->OnFrameTrackingFinishedDelegate.AddLambda(
			[InPromotedFrame, &bTrackingSucceeded, &TrackingErrorMessage, &TrackingDiagnosticsWarning, &bDepthDiagnosticsUnavailable](UMetaHumanIdentityPromotedFrame* InTrackedFrame,
				bool bInSucceeded, const FString& InErrorMessage, const FText& InDiagnosticsWarning, bool bInDepthDiagnosticsUnavailable)
			{
				if (InTrackedFrame == InPromotedFrame)
				{
					bTrackingSucceeded = bInSucceeded;
					TrackingErrorMessage = InErrorMessage;
					TrackingDiagnosticsWarning = InDiagnosticsWarning;
					bDepthDiagnosticsUnavailable = bInDepthDiagnosticsUnavailable;
				}
			});
		const FScopedBlockingTracking BlockingTracking(InIdentity);
		InIdentity->StartFrameTrackingPipeline(InImageSamples, InImageSize.X, InImageSize.Y, InDepthFramePath, InPose, InPromotedFrame, false);
		InIdentity->OnFrameTrackingFinishedDelegate.Remove(TrackingFinishedHandle);
	}

	FrameResult.Base = MakeMutationResult(InIdentity, InIdentity->GetPathName());
	FrameResult.bHasValidContourData = InPromotedFrame->FrameContoursContainActiveData();

	// The pipeline writes contours as frames complete and reports its exit status afterwards, so contours alone do not
	// mean tracking succeeded.
	if (!bTrackingSucceeded)
	{
		InPose->RemovePromotedFrame(InPromotedFrame);
		InResult->Fail(MakeIdentityError(TEXT("TrackingFailed"),
			FString::Printf(TEXT("Tracking %s at index %d failed%s, so the frame was not promoted."), *InFrameLabel, PromotedFrameIndex,
				TrackingErrorMessage.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(": %s"), *TrackingErrorMessage)),
			InRetryRecovery));
		return;
	}
	if (!FrameResult.bHasValidContourData)
	{
		InPose->RemovePromotedFrame(InPromotedFrame);
		InResult->Fail(MakeIdentityError(TEXT("TrackingProducedNoContours"),
			FString::Printf(TEXT("%s at index %d produced no valid contour data from tracking, so the frame cannot contribute to the solve."), *CapitalizedFrameLabel, PromotedFrameIndex),
			InRetryRecovery));
		return;
	}

	// As the editor's Front View toggle does, one frame of the pose is the front view.
	if (bInIsFrontView)
	{
		for (UMetaHumanIdentityPromotedFrame* OtherFrame : InPose->PromotedFrames)
		{
			if (OtherFrame && OtherFrame != InPromotedFrame && OtherFrame->bIsFrontView)
			{
				OtherFrame->Modify();
				OtherFrame->bIsFrontView = false;
			}
		}
	}

	if (!TrackingDiagnosticsWarning.IsEmpty())
	{
		FrameResult.Base.Warning = FString::Printf(TEXT("Frame contour tracking diagnostics found a potential issue with the data: %s"), *TrackingDiagnosticsWarning.ToString());
	}
	else if (bDepthDiagnosticsUnavailable)
	{
		FrameResult.Base.Warning = TEXT("Depth footage is present but depth diagnostics could not be performed. The camera calibration may be missing its depth calibration entry, so depth-related quality checks were skipped.");
	}

	// OverlayImage is left unset on every path except a fully rendered overlay, and is never assigned a
	// default-constructed image. The transport treats a set-but-empty image as a malformed media slot and fails the whole
	// tool call, which would discard a frame that was promoted and tracked successfully; an unset optional is the
	// documented signal for "no image this run" and is skipped harmlessly.
	if (InOptions.bIncludeOverlayImage)
	{
		// Read only after the valid-contour gate above. GetFrameTrackingContourData dereferences the frame's contour data
		// without a null check of its own, and the gate is what establishes that the data exists.
		const FFrameTrackingContourData* ContourData = InPromotedFrame->GetFrameTrackingContourData();

		FToolsetImage OverlayImage;
		FString OverlayReason;
		if (ContourData == nullptr)
		{
			FrameResult.OverlayReason = TEXT("The promoted frame exposed no tracked contour data, so no overlay could be rendered. The tracking result itself is unaffected.");
		}
		else if (BuildTrackedPointOverlay(InImageSamples, InImageSize, *ContourData, InOptions, OverlayImage, OverlayReason))
		{
			FrameResult.OverlayImage = MoveTemp(OverlayImage);
		}
		else
		{
			// A failed overlay never fails the call: the frame is promoted and tracked, and the overlay is only a visual aid.
			FrameResult.OverlayReason = MoveTemp(OverlayReason);
		}
	}
	else
	{
		FrameResult.OverlayReason = TEXT("Overlay image not requested");
	}

	InResult->CompleteFrame(MoveTemp(FrameResult));
}

/** The bounds of a Static or Skeletal Mesh as placed at the origin, or false for any other object. */
static bool GetMeshBounds(const UObject* InMesh, FBoxSphereBounds& OutBounds)
{
	if (const UStaticMesh* StaticMesh = Cast<UStaticMesh>(InMesh))
	{
		OutBounds = StaticMesh->GetBounds();
		return true;
	}
	if (const USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(InMesh))
	{
		OutBounds = SkeletalMesh->GetBounds();
		return true;
	}
	return false;
}

/** Sets InOutView's location and rotation to look at the mesh's head from the front, at InOutView's field of view. */
static void FrameMeshFromFront(const FBoxSphereBounds& InBounds, FMetaHumanIdentityCameraView& InOutView)
{
	// A mesh taller than a head is taken as a body standing on its feet, with its head at the top.
	constexpr double BodyHeight = 60.0;
	constexpr double HeadHeight = 30.0;
	FVector Center = InBounds.Origin;
	FVector Extent = InBounds.BoxExtent;
	if (Extent.Z * 2.0 > BodyHeight)
	{
		Center.Z = InBounds.Origin.Z + Extent.Z - HeadHeight * 0.5;
		Extent.Z = HeadHeight * 0.5;
		Extent.X = FMath::Min(Extent.X, HeadHeight * 0.5);
	}

	// Fits the framed part's width and height, with a margin, into the view at the depth of its centre.
	const double HalfSize = FMath::Max(Extent.X, Extent.Z) * 1.1;
	const double Distance = FMath::Max(HalfSize / FMath::Tan(FMath::DegreesToRadians(InOutView.FieldOfView * 0.5)), Extent.Y + 10.0);

	InOutView.Location = FVector(Center.X, Center.Y + Distance, Center.Z);
	InOutView.Rotation = FRotator(0.0, -90.0, 0.0);
}

static EViewModeIndex GetViewMode(EMetaHumanIdentityCameraLighting InLighting)
{
	switch (InLighting)
	{
		case EMetaHumanIdentityCameraLighting::Lit:
			return EViewModeIndex::VMI_Lit;
		case EMetaHumanIdentityCameraLighting::LightingOnly:
			return EViewModeIndex::VMI_LightingOnly;
		default:
			return EViewModeIndex::VMI_Unlit;
	}
}

/**
 * Renders InTargetMesh from InFrame's camera into OutSamples at the tracker's image size, as the Identity editor's Track
 * Current captures a camera frame: the mesh alone, with the frame's field of view, view mode and fixed exposure. The scene
 * is a preview scene of its own, so no asset editor is needed.
 */
static bool RenderCameraFrame(UObject* InTargetMesh, const UMetaHumanIdentityCameraFrame* InFrame, TArray<FColor>& OutSamples, FString& OutError)
{
	FPreviewScene PreviewScene(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false).SetTransactional(false));

	UMeshComponent* MeshComponent = nullptr;
	if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(InTargetMesh))
	{
		UStaticMeshComponent* StaticMeshComponent = NewObject<UStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		StaticMeshComponent->SetStaticMesh(StaticMesh);
		MeshComponent = StaticMeshComponent;
	}
	else if (USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(InTargetMesh))
	{
		USkeletalMeshComponent* SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		SkeletalMeshComponent->SetSkeletalMesh(SkeletalMesh);
		MeshComponent = SkeletalMeshComponent;
	}
	check(MeshComponent);
	PreviewScene.AddComponent(MeshComponent, FTransform::Identity);
	MeshComponent->SetTextureForceResidentFlag(true);

	const FIntPoint ImageSize = UMetaHumanIdentityPromotedFrame::DefaultTrackerImageSize;
	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient);
	RenderTarget->InitAutoFormat(ImageSize.X, ImageSize.Y);
	RenderTarget->UpdateResourceImmediate(false);

	// As FMetaHumanIdentityAssetEditorToolkit::CreateSceneCaptureComponent and CaptureSceneForPromotedFrame set it up.
	USceneCaptureComponent2D* SceneCapture = NewObject<USceneCaptureComponent2D>(GetTransientPackage(), NAME_None, RF_Transient);
	SceneCapture->TextureTarget = RenderTarget;
	SceneCapture->CaptureSource = ESceneCaptureSource::SCS_FinalToneCurveHDR;
	SceneCapture->bCaptureEveryFrame = false;
	SceneCapture->bCaptureOnMovement = false;
	SceneCapture->bAlwaysPersistRenderingState = true;
	SceneCapture->PostProcessSettings = FMetaHumanEditorViewportClient::GetDefaultPostProcessSettings();
	const float Exposure = UMetaHumanViewportSettings::IsExtendDefaultLuminanceRangeEnabled() ? InFrame->FixedEV100 : EV100ToLuminance(InFrame->FixedEV100);
	SceneCapture->PostProcessSettings.AutoExposureMinBrightness = Exposure;
	SceneCapture->PostProcessSettings.AutoExposureMaxBrightness = Exposure;
	SceneCapture->FOVAngle = InFrame->CameraViewFOV;
	SceneCapture->ShowFlags = FEngineShowFlags{ ESFIM_Editor };
	SceneCapture->ShowFlags.SetSelectionOutline(false);
	SceneCapture->ShowFlags.SetAntiAliasing(false);
	EngineShowFlagOverride(ESFIM_Editor, InFrame->ViewMode, SceneCapture->ShowFlags, false);
	PreviewScene.AddComponent(SceneCapture, InFrame->GetCameraTransform());

	// The mesh's shaders are compiled when it is first drawn, and until then it is drawn with the default material, so
	// capture again until nothing is left to compile. Tracking on a default material or low texture mips gives poor markers.
	constexpr int32 MaxCaptures = 5;
	for (int32 Capture = 1; ; ++Capture)
	{
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		FAssetCompilingManager::Get().FinishAllCompilation();
		IStreamingManager::Get().StreamAllResources(10.0f);

		SceneCapture->CaptureScene();
		FlushRenderingCommands();

		const bool bStillCompiling = (GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) || FAssetCompilingManager::Get().GetNumRemainingAssets() > 0;
		if (!bStillCompiling || Capture == MaxCaptures)
		{
			break;
		}
	}

	if (!UKismetRenderingLibrary::ReadRenderTarget(RenderTarget, RenderTarget, OutSamples) || OutSamples.Num() != ImageSize.X * ImageSize.Y)
	{
		OutError = MakeIdentityError(TEXT("RenderFailed"),
			FString::Printf(TEXT("The camera frame of mesh '%s' could not be rendered and read back."), *InTargetMesh->GetName()),
			TEXT("Retry; if it fails again, check the editor log for rendering errors."));
		return false;
	}
	return true;
}

}

UMetaHumanIdentityMutationAsyncResult* UMetaHumanAnimatorScriptingSubsystem::CreateIdentityFromFootage(UFootageCaptureData* CaptureData, bool bAddTeethPose, FMetaHumanAnimatorOutputLocation OutputLocation)
{
	using UE::AsyncFunctionResult::MakeErrorResult;

	if (!IsValid(CaptureData))
	{
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:CaptureData"),
			TEXT("CaptureData is null or pending destruction."),
			TEXT("Pass an existing UFootageCaptureData asset; this parameter is required.")));
	}
	const FString CaptureDataAccessError = UE::MetaHumanAnimatorScripting::Private::GetAssetAccessError(CaptureData, false);
	if (!CaptureDataAccessError.IsEmpty())
	{
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:CaptureData"), CaptureDataAccessError,
			TEXT("Use footage the user can access, or ask the user which footage to use.")));
	}

	UFootageCaptureData::FVerifyResult VerifyResult = CaptureData->VerifyData(ECaptureDataInitializedCheck::Full);
	if (!VerifyResult.HasValue())
	{
		// The lower-layer text is appended as bounded diagnostic detail rather than forming the condition itself, so the
		// model-facing contract does not change when engine wording does.
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InputUnavailable"),
			FString::Printf(TEXT("The supplied footage capture data failed verification and cannot be used to create an identity. Engine detail: %s"), *VerifyResult.GetError()),
			TEXT("Re-ingest or repair the footage asset, then retry.")));
	}

	FString ResolvedPackagePath;
	FString ResolvedAssetName;
	bool bNameIsExplicit = false;
	FString DestinationError;
	if (!UE::MetaHumanAnimatorScripting::Private::ResolveAssetDestination(OutputLocation.PackagePath, OutputLocation.AssetName, CaptureData,
		ResolvedPackagePath, ResolvedAssetName, bNameIsExplicit, DestinationError))
	{
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(DestinationError);
	}

	UMetaHumanIdentityMutationAsyncResult* Result = NewObject<UMetaHumanIdentityMutationAsyncResult>();

	FString IdentityAssetPath;
	FString FinalAssetName;
	UMetaHumanIdentity* Identity = UE::MetaHumanAnimatorScripting::Private::CreateIdentityAsset(Result, ResolvedPackagePath,
		ResolvedAssetName, bNameIsExplicit, IdentityAssetPath, FinalAssetName);
	if (Identity == nullptr)
	{
		return Result;
	}

	TArray<UObject*> AssetsToDiscardOnFailure;
	AssetsToDiscardOnFailure.Add(Identity);

	if (!UE::MetaHumanAnimatorScripting::Private::PopulateIdentityComponents(Result, Identity, CaptureData, bAddTeethPose, AssetsToDiscardOnFailure))
	{
		return Result;
	}

	Result->Complete(UE::MetaHumanAnimatorScripting::Private::MakeMutationResult(Identity, IdentityAssetPath));
	return Result;
}

UMetaHumanIdentityMutationAsyncResult* UMetaHumanAnimatorScriptingSubsystem::CreateIdentityFromMesh(UObject* Mesh, FMetaHumanAnimatorOutputLocation OutputLocation)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;
	using UE::AsyncFunctionResult::MakeErrorResult;

	if (!IsValid(Mesh))
	{
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(MakeIdentityError(TEXT("InvalidParams:Mesh"),
			TEXT("Mesh is null or pending destruction."),
			TEXT("Pass an existing Static or Skeletal Mesh or Mesh Capture Data asset; this parameter is required.")));
	}
	check(Mesh);
	UMeshCaptureData* ExistingCaptureData = Cast<UMeshCaptureData>(Mesh);
	if (!ExistingCaptureData && !Mesh->IsA<UStaticMesh>() && !Mesh->IsA<USkeletalMesh>())
	{
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(MakeIdentityError(TEXT("InvalidParams:Mesh"),
			FString::Printf(TEXT("'%s' is a %s, not a Static or Skeletal Mesh or Mesh Capture Data."), *Mesh->GetName(), *Mesh->GetClass()->GetName()),
			TEXT("Pass a Static or Skeletal Mesh of a head, or a Mesh Capture Data of one. For footage, call CreateIdentityFromFootage.")));
	}
	const FString MeshAccessError = GetAssetAccessError(Mesh, false);
	if (!MeshAccessError.IsEmpty())
	{
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(MakeIdentityError(TEXT("InvalidParams:Mesh"), MeshAccessError,
			TEXT("Use a mesh the user can access, or ask the user which mesh to use.")));
	}

	// An existing Mesh Capture Data is used as it is, so it is checked before anything is created.
	if (ExistingCaptureData)
	{
		UObject* TargetMesh = ExistingCaptureData->TargetMesh;
		if (!IsValid(TargetMesh) || (!TargetMesh->IsA<UStaticMesh>() && !TargetMesh->IsA<USkeletalMesh>()))
		{
			return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(MakeIdentityError(TEXT("InvalidParams:Mesh"),
				FString::Printf(TEXT("Mesh Capture Data '%s' has no Static or Skeletal Mesh."), *ExistingCaptureData->GetName()),
				TEXT("Set its Target Mesh in the asset, or pass the mesh itself.")));
		}
		const FString TargetMeshAccessError = GetAssetAccessError(TargetMesh, false);
		if (!TargetMeshAccessError.IsEmpty())
		{
			return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(MakeIdentityError(TEXT("InvalidParams:Mesh"), TargetMeshAccessError,
				TEXT("Use a Mesh Capture Data whose mesh the user can access, or ask the user which mesh to use.")));
		}
		if (!ExistingCaptureData->IsInitialized(ECaptureDataInitializedCheck::Full))
		{
			return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(MakeIdentityError(TEXT("InputUnavailable"),
				FString::Printf(TEXT("Mesh Capture Data '%s' cannot be used as capture data."), *ExistingCaptureData->GetName()),
				TEXT("Pass the mesh itself, or a Mesh Capture Data of a Static or Skeletal Mesh with geometry.")));
		}
	}

	FString ResolvedPackagePath;
	FString ResolvedAssetName;
	bool bNameIsExplicit = false;
	FString DestinationError;
	if (!ResolveAssetDestination(OutputLocation.PackagePath, OutputLocation.AssetName, Mesh, ResolvedPackagePath, ResolvedAssetName, bNameIsExplicit, DestinationError))
	{
		return MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(DestinationError);
	}

	UMetaHumanIdentityMutationAsyncResult* Result = NewObject<UMetaHumanIdentityMutationAsyncResult>();

	FString IdentityAssetPath;
	FString FinalAssetName;
	UMetaHumanIdentity* Identity = CreateIdentityAsset(Result, ResolvedPackagePath, ResolvedAssetName, bNameIsExplicit, IdentityAssetPath, FinalAssetName);
	if (Identity == nullptr)
	{
		return Result;
	}

	// Only the assets this call creates are discarded on failure, never a Mesh Capture Data the caller passed.
	TArray<UObject*> AssetsToDiscardOnFailure;
	AssetsToDiscardOnFailure.Add(Identity);

	UMeshCaptureData* CaptureData = ExistingCaptureData;
	if (!CaptureData)
	{
		// As the editor's Create Components From Mesh does: a Mesh Capture Data beside the Identity, named after the mesh.
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		FString CaptureDataName;
		FString UnusedPackageName;
		AssetTools.CreateUniqueAssetName(ResolvedPackagePath / Mesh->GetName(), TEXT("_CaptureData"), UnusedPackageName, CaptureDataName);
		CaptureData = Cast<UMeshCaptureData>(AssetTools.CreateAsset(CaptureDataName, ResolvedPackagePath, UMeshCaptureData::StaticClass(), nullptr));
		if (!IsValid(CaptureData))
		{
			DiscardPartiallyCreatedAssets(AssetsToDiscardOnFailure);
			Result->Fail(MakeIdentityError(TEXT("AssetCreationFailed"),
				FString::Printf(TEXT("A Mesh Capture Data asset could not be created at package path '%s'."), *ResolvedPackagePath),
				TEXT("Nothing was left behind. Verify the destination is writable, then retry.")));
			return Result;
		}
		AssetsToDiscardOnFailure.Add(CaptureData);
		CaptureData->Modify();
		CaptureData->TargetMesh = Mesh;

		if (!CaptureData->IsInitialized(ECaptureDataInitializedCheck::Full))
		{
			DiscardPartiallyCreatedAssets(AssetsToDiscardOnFailure);
			Result->Fail(MakeIdentityError(TEXT("InputUnavailable"),
				FString::Printf(TEXT("Mesh '%s' cannot be used as capture data."), *Mesh->GetName()),
				TEXT("Nothing was left behind. Pass a Static or Skeletal Mesh with geometry.")));
			return Result;
		}
	}

	if (!PopulateIdentityComponents(Result, Identity, CaptureData, false, AssetsToDiscardOnFailure))
	{
		return Result;
	}

	Result->Complete(MakeMutationResult(Identity, IdentityAssetPath));
	return Result;
}

UMetaHumanIdentityMutationAsyncResult* UMetaHumanAnimatorScriptingSubsystem::AddIdentityTeethPose(UMetaHumanIdentity* Identity)
{
	FString ResolveError;
	UMetaHumanIdentityFace* Face = UE::MetaHumanAnimatorScripting::Private::ResolveFaceForMutation(Identity, ResolveError);
	if (Face == nullptr)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(ResolveError);
	}
	check(Identity);

	UMetaHumanIdentityMutationAsyncResult* Result = NewObject<UMetaHumanIdentityMutationAsyncResult>();
	Result->AttachIdentity(Identity);

	if (Face->FindPoseByType(EIdentityPoseType::Teeth) != nullptr)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(
			TEXT("InvalidState:TeethPoseAlreadyExists"),
			FString::Printf(TEXT("The identity '%s' already has a Teeth pose."), *Identity->GetName()),
			TEXT("Do not call AddIdentityTeethPose again. To use the existing teeth pose, call PromoteAndTrackFrame with PoseType Teeth.")));
		return Result;
	}

	if (!Identity->CanAddPoseOfClass(UMetaHumanIdentityPose::StaticClass(), EIdentityPoseType::Teeth))
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(
			TEXT("InvalidState:CannotAddTeethPose"),
			TEXT("The identity cannot accept a Teeth pose in its current state."),
			TEXT("Inspect the identity asset in the MetaHuman Identity editor.")));
		return Result;
	}

	UMetaHumanIdentityPose* NeutralPose = Face->FindPoseByType(EIdentityPoseType::Neutral);
	UFootageCaptureData* ResolvedCaptureData = NeutralPose != nullptr ? Cast<UFootageCaptureData>(NeutralPose->GetCaptureData()) : nullptr;
	if (!NeutralPose || !ResolvedCaptureData || !IsValid(ResolvedCaptureData))
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(
			TEXT("InvalidState:NoNeutralPose"),
			TEXT("Cannot inherit capture data because the identity has no Neutral pose holding footage capture data."),
			TEXT("Re-create the identity with CreateIdentityFromFootage using valid footage capture data.")));
		return Result;
	}

	// The pose's cached validity flag is only refreshed when its capture data is reassigned, so verify the footage as it is now.
	UFootageCaptureData::FVerifyResult InheritedVerifyResult = ResolvedCaptureData->VerifyData(ECaptureDataInitializedCheck::Full);
	if (InheritedVerifyResult.HasError())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(
			TEXT("InputUnavailable"),
			FString::Printf(TEXT("The Neutral pose footage failed verification and cannot be inherited. Engine detail: %s"), *InheritedVerifyResult.GetError()),
			TEXT("Re-ingest or repair the Neutral footage asset, then retry.")));
		return Result;
	}

	// PopulateCameraNames clears InOutCamera when no views exist, and silently substitutes the first view for
	// an unknown name. Check camera list emptiness directly so zero views is distinguished from a stale name.
	TArray<TSharedPtr<FString>> NeutralCameras;
	FString ResolvedCamera = NeutralPose->Camera;
	UFootageCaptureData::PopulateCameraNames(ResolvedCaptureData, ResolvedCamera, NeutralCameras);
	if (NeutralCameras.IsEmpty() || ResolvedCamera.IsEmpty())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(
			TEXT("InputUnavailable"),
			TEXT("The inherited neutral footage exposes no named camera view to read frames from."),
			TEXT("Re-ingest or repair the footage asset, then retry.")));
		return Result;
	}

	if (!NeutralPose->Camera.IsEmpty() && ResolvedCamera != NeutralPose->Camera)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(
			TEXT("InputUnavailable"),
			FString::Printf(TEXT("The Neutral pose camera '%s' is not a camera view of its footage."), *NeutralPose->Camera),
			TEXT("Select a valid camera on the Neutral pose in the MetaHuman Identity editor, then retry.")));
		return Result;
	}

	// All prerequisite and asset validation is complete above this point. Defensive checks below verify successful
	// pose construction and attachment. bFitEyes keeps its constructor default, as in the editor's add-pose path;
	// the engine only reads it on the Neutral pose. Adding the pose is one undo step.
	const FScopedTransaction Transaction(UMetaHumanIdentity::IdentityTransactionContext, LOCTEXT("AddIdentityTeethPose", "Add Teeth Pose to MetaHuman Identity"), Identity);
	Face->Modify();

	UMetaHumanIdentityPose* NewTeethPose = NewObject<UMetaHumanIdentityPose>(Face, UMetaHumanIdentityPose::StaticClass(), NAME_None, RF_Transactional);
	Face->AddPoseOfType(EIdentityPoseType::Teeth, NewTeethPose);

	if (Face->FindPoseByType(EIdentityPoseType::Teeth) != NewTeethPose)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(
			TEXT("ComponentCreationFailed"),
			TEXT("The Teeth pose could not be attached to the Face component."),
			TEXT("Inspect the identity asset in the MetaHuman Identity editor.")));
		return Result;
	}

	// SetCaptureData resets Camera to the footage's first view, so the resolved camera is applied afterwards.
	NewTeethPose->SetCaptureData(ResolvedCaptureData);
	NewTeethPose->Camera = MoveTemp(ResolvedCamera);

	Identity->MarkPackageDirty();

	Result->Complete(UE::MetaHumanAnimatorScripting::Private::MakeMutationResult(Identity, Identity->GetPathName()));
	return Result;
}

UMetaHumanIdentityFrameAsyncResult* UMetaHumanAnimatorScriptingSubsystem::PromoteAndTrackFrame(UMetaHumanIdentity* Identity, EIdentityPoseType PoseType, int32 FrameNumber, bool bIsFrontView, FMetaHumanIdentityFrameTrackingOptions Options)
{
	using UE::AsyncFunctionResult::MakeErrorResult;

	if (!IsValid(Identity))
	{
		return MakeErrorResult<UMetaHumanIdentityFrameAsyncResult>(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:Identity"),
			TEXT("Identity is null or pending destruction."),
			TEXT("Pass the identity returned by CreateIdentityFromFootage; this parameter is required.")));
	}
	const FString AccessError = UE::MetaHumanAnimatorScripting::Private::GetAssetAccessError(Identity, true);
	if (!AccessError.IsEmpty())
	{
		return MakeErrorResult<UMetaHumanIdentityFrameAsyncResult>(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:Identity"), AccessError,
			TEXT("Use an Identity the user can edit, or ask the user which Identity to use.")));
	}

	UMetaHumanIdentityFrameAsyncResult* Result = NewObject<UMetaHumanIdentityFrameAsyncResult>();
	Result->AttachIdentity(Identity);

	if (PoseType != EIdentityPoseType::Neutral && PoseType != EIdentityPoseType::Teeth)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:PoseType"),
			TEXT("PoseType must be Neutral or Teeth."),
			TEXT("Use Neutral for the primary face solve.")));
		return Result;
	}

	UMetaHumanIdentityFace* FacePart = Identity->FindPartOfClass<UMetaHumanIdentityFace>();
	if (FacePart == nullptr)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:NoFacePart"),
			TEXT("The identity has no Face component."),
			TEXT("Call CreateIdentityFromFootage first.")));
		return Result;
	}

	UMetaHumanIdentityPose* Pose = FacePart->FindPoseByType(PoseType);
	if (Pose == nullptr)
	{
		const FString Recovery = (PoseType == EIdentityPoseType::Teeth)
			? TEXT("Call AddIdentityTeethPose to add a teeth pose to the identity, then retry.")
			: TEXT("Recreate the identity from footage with the required pose, then retry.");

		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:NoPose"),
			FString::Printf(TEXT("The identity has no %s pose."), *UMetaHumanIdentityPose::PoseTypeAsString(PoseType)),
			Recovery));
		return Result;
	}

	UFootageCaptureData* Footage = Cast<UFootageCaptureData>(Pose->GetCaptureData());
	if (!IsValid(Footage))
	{
		const bool bMeshBased = IsValid(Cast<UMeshCaptureData>(Pose->GetCaptureData()));
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("Unsupported:SourceData"),
			bMeshBased ? TEXT("The pose is mesh-based, so it has no footage frames to promote.") : TEXT("The pose source does not provide footage frames that can be promoted."),
			bMeshBased ? TEXT("Call PromoteAndTrackCameraFrame to promote and track a camera view of the mesh.") : TEXT("Use an identity created from verified footage.")));
		return Result;
	}

	if (FrameNumber < 0)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:FrameNumber"),
			FString::Printf(TEXT("FrameNumber %d is negative."), FrameNumber),
			TEXT("Ask the user which footage frame to promote; do not guess.")));
		return Result;
	}

	if (FFrameRange::ContainsFrame(FrameNumber, Pose->GetRateMatchingExcludedFrameRanges()))
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:FrameExcluded"),
			FString::Printf(TEXT("Frame %d cannot be promoted because it has no matching depth data due to differing RGB and depth frame rates."), FrameNumber),
			TEXT("Ask the user to pick an adjacent or different frame that has corresponding depth data, then retry.")));
		return Result;
	}

	const FString ValidityError = UE::MetaHumanAnimatorScripting::Private::ClassifyFrameValidity(Pose->GetIsFrameValid(FrameNumber), FrameNumber);
	if (!ValidityError.IsEmpty())
	{
		Result->Fail(ValidityError);
		return Result;
	}

	const FString Camera = UE::MetaHumanAnimatorScripting::Private::ResolvePoseCamera(Pose, Footage);
	if (Camera.IsEmpty())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InputUnavailable"),
			TEXT("The footage exposes no named camera view to read frames from."),
			TEXT("Re-ingest or repair the footage asset, then retry.")));
		return Result;
	}

	int32 ExistingFrameIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Pose->PromotedFrames.Num(); ++Index)
	{
		UMetaHumanIdentityPromotedFrame* CandidateFrame = Pose->PromotedFrames[Index];
		if (const UMetaHumanIdentityFootageFrame* CandidateFootageFrame = Cast<UMetaHumanIdentityFootageFrame>(CandidateFrame))
		{
			if (CandidateFootageFrame->FrameNumber == FrameNumber)
			{
				ExistingFrameIndex = Index;
				break;
			}
		}
	}

	if (ExistingFrameIndex != INDEX_NONE)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:FrameAlreadyPromoted"),
			FString::Printf(TEXT("Frame %d is already promoted on the %s pose at index %d."),
				FrameNumber,
				*UMetaHumanIdentityPose::PoseTypeAsString(PoseType),
				ExistingFrameIndex),
			FString::Printf(TEXT("Do not promote frame %d again; tracking is performed automatically during promotion. Proceed with the workflow using the existing frame or select a different frame number."), FrameNumber)));
		return Result;
	}

	const FString ImagePath = UPromotedFrameUtils::GetImagePathForFrame(Footage, Camera, FrameNumber, true, Pose->TimecodeAlignment);
	const FString DepthFramePath = UPromotedFrameUtils::GetImagePathForFrame(Footage, Camera, FrameNumber, false, Pose->TimecodeAlignment);

	FIntPoint ImageSize = FIntPoint::ZeroValue;
	TArray<FColor> ImageSamples;
	if (!UPromotedFrameUtils::GetPromotedFrameAsPixelArrayFromDisk(ImagePath, ImageSize, ImageSamples))
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InputUnavailable"),
			FString::Printf(TEXT("The image for frame %d could not be read from '%s'."), FrameNumber, *ImagePath),
			TEXT("Verify the footage's image sequence is present on disk, then retry.")));
		return Result;
	}

	if (Identity->IsFrameTrackingPipelineProcessing())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:TrackingAlreadyRunning"),
			TEXT("The identity is already running a frame tracking pipeline, and it supports only one at a time."),
			TEXT("Wait for the in-flight tracking to finish, then retry.")));
		return Result;
	}

	// A promoted frame takes its contour tracker from the pose, and tracking without one would dereference null.
	if (!Pose->IsDefaultTrackerValid())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:NoContourTracker"),
			FString::Printf(TEXT("The %s pose has no default contour tracker that can process, so its frames cannot be tracked."), *StaticEnum<EIdentityPoseType>()->GetNameStringByValue(static_cast<int64>(PoseType))),
			TEXT("Set a valid Default Tracker on the pose in the MetaHuman Identity asset editor, then retry.")));
		return Result;
	}

	// Promoting and tracking the frame is one undo step.
	const FScopedTransaction Transaction(UMetaHumanIdentity::IdentityTransactionContext, LOCTEXT("PromoteAndTrackFrame", "Promote and Track Frame"), Identity);
	Pose->Modify();

	int32 PromotedFrameIndex = INDEX_NONE;
	UMetaHumanIdentityPromotedFrame* PromotedFrame = Pose->AddNewPromotedFrame(PromotedFrameIndex);
	if (PromotedFrame == nullptr)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("FramePromotionFailed"),
			FString::Printf(TEXT("A promoted frame could not be created on the %s pose."), *UMetaHumanIdentityPose::PoseTypeAsString(PoseType)),
			TEXT("Inspect the identity in the editor; this indicates the pose is misconfigured.")));
		return Result;
	}

	PromotedFrame->bIsFrontView = bIsFrontView;
	PromotedFrame->bUseToSolve = true;

	UMetaHumanIdentityFootageFrame* FootageFrame = Cast<UMetaHumanIdentityFootageFrame>(PromotedFrame);
	if (FootageFrame == nullptr)
	{
		Pose->RemovePromotedFrame(PromotedFrame);
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("Unsupported:SourceData"),
			TEXT("The promoted frame type does not provide footage frame data."),
			TEXT("Use an identity created from verified footage.")));
		return Result;
	}

	FootageFrame->FrameNumber = FrameNumber;
	UPromotedFrameUtils::InitializeContourDataForFootageFrame(Pose, FootageFrame);

	FMetaHumanIdentityFrameResult FrameResult;
	FrameResult.FrameNumber = FrameNumber;
	FrameResult.PromotedFrameIndex = PromotedFrameIndex;
	UE::MetaHumanAnimatorScripting::Private::TrackPromotedFrameAndComplete(Result, Identity, Pose, PromotedFrame, ImageSamples, ImageSize, DepthFramePath,
		bIsFrontView, Options, MoveTemp(FrameResult), FString::Printf(TEXT("frame %d"), FrameNumber),
		TEXT("Ask the user for a frame where the face is clearly visible and unoccluded, then retry."));
	return Result;
}
UMetaHumanIdentityFrameAsyncResult* UMetaHumanAnimatorScriptingSubsystem::PromoteAndTrackCameraFrame(UMetaHumanIdentity* Identity, EIdentityPoseType PoseType, bool bIsFrontView, FMetaHumanIdentityCameraView View, FMetaHumanIdentityFrameTrackingOptions Options)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;
	using UE::AsyncFunctionResult::MakeErrorResult;

	if (!IsValid(Identity))
	{
		return MakeErrorResult<UMetaHumanIdentityFrameAsyncResult>(MakeIdentityError(TEXT("InvalidParams:Identity"),
			TEXT("Identity is null or pending destruction."),
			TEXT("Pass the identity returned by CreateIdentityFromMesh; this parameter is required.")));
	}
	const FString AccessError = GetAssetAccessError(Identity, true);
	if (!AccessError.IsEmpty())
	{
		return MakeErrorResult<UMetaHumanIdentityFrameAsyncResult>(MakeIdentityError(TEXT("InvalidParams:Identity"), AccessError,
			TEXT("Use an Identity the user can edit, or ask the user which Identity to use.")));
	}
	check(Identity);

	UMetaHumanIdentityFrameAsyncResult* Result = NewObject<UMetaHumanIdentityFrameAsyncResult>();
	Result->AttachIdentity(Identity);

	if (PoseType != EIdentityPoseType::Neutral && PoseType != EIdentityPoseType::Teeth)
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidParams:PoseType"),
			TEXT("PoseType must be Neutral or Teeth."),
			TEXT("Use Neutral for the primary face solve.")));
		return Result;
	}

	UMetaHumanIdentityFace* FacePart = Identity->FindPartOfClass<UMetaHumanIdentityFace>();
	if (FacePart == nullptr)
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidState:NoFacePart"),
			TEXT("The identity has no Face component."),
			TEXT("Call CreateIdentityFromMesh first.")));
		return Result;
	}

	UMetaHumanIdentityPose* Pose = FacePart->FindPoseByType(PoseType);
	if (Pose == nullptr)
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidState:NoPose"),
			FString::Printf(TEXT("The identity has no %s pose."), *UMetaHumanIdentityPose::PoseTypeAsString(PoseType)),
			PoseType == EIdentityPoseType::Teeth
				? TEXT("Add a teeth pose with its mesh in the MetaHuman Identity asset editor, or use Neutral.")
				: TEXT("Recreate the identity with CreateIdentityFromMesh, then retry.")));
		return Result;
	}

	UMeshCaptureData* MeshCaptureData = Cast<UMeshCaptureData>(Pose->GetCaptureData());
	if (!IsValid(MeshCaptureData))
	{
		const bool bFootageBased = IsValid(Cast<UFootageCaptureData>(Pose->GetCaptureData()));
		Result->Fail(MakeIdentityError(bFootageBased ? TEXT("Unsupported:SourceData") : TEXT("InvalidState:NoCaptureData"),
			bFootageBased ? TEXT("The pose is footage-based, so it has no mesh to render camera frames of.") : TEXT("The pose has no mesh capture data."),
			bFootageBased ? TEXT("Call PromoteAndTrackFrame with a footage frame number supplied by the user.") : TEXT("Recreate the identity with CreateIdentityFromMesh, then retry.")));
		return Result;
	}

	UObject* TargetMesh = MeshCaptureData->TargetMesh;
	FBoxSphereBounds MeshBounds;
	if (!IsValid(TargetMesh) || !GetMeshBounds(TargetMesh, MeshBounds))
	{
		Result->Fail(MakeIdentityError(TEXT("InputUnavailable"),
			FString::Printf(TEXT("The pose's Mesh Capture Data '%s' has no Static or Skeletal Mesh."), *MeshCaptureData->GetName()),
			TEXT("Set its Target Mesh in the asset, or recreate the identity with CreateIdentityFromMesh.")));
		return Result;
	}
	const FString MeshAccessError = GetAssetAccessError(TargetMesh, false);
	if (!MeshAccessError.IsEmpty())
	{
		Result->Fail(MakeIdentityError(TEXT("InputUnavailable"), MeshAccessError,
			TEXT("Use an Identity whose mesh the user can access.")));
		return Result;
	}

	if (!FMath::IsFinite(View.FieldOfView) || View.FieldOfView <= 0.0f || View.FieldOfView > 170.0f)
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidParams:View"),
			FString::Printf(TEXT("FieldOfView %g is not a field of view from above 0 to 170 degrees."), View.FieldOfView),
			TEXT("Pass {} for the default of 45 degrees.")));
		return Result;
	}
	if (View.EV100.IsSet() && !FMath::IsFinite(View.EV100.GetValue()))
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidParams:View"), TEXT("EV100 is not a finite number."),
			TEXT("Leave EV100 unset for the editor's default exposure.")));
		return Result;
	}
	if (View.bAutomatic)
	{
		FrameMeshFromFront(MeshBounds, View);
	}
	else if (View.Location.ContainsNaN() || View.Rotation.ContainsNaN())
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidParams:View"), TEXT("Location or Rotation is not a finite number."),
			TEXT("Pass finite values, or set bAutomatic true for the automatic front view.")));
		return Result;
	}
	View.bAutomatic = false;
	View.EV100 = View.EV100.Get(UMetaHumanViewportSettings::GetDefaultViewportBrightness());

	if (GUsingNullRHI || !FApp::CanEverRender())
	{
		Result->Fail(MakeIdentityError(TEXT("Unsupported:NoRenderer"),
			TEXT("The editor is running without a renderer (-nullrhi), so the camera frame cannot be rendered."),
			TEXT("Run the editor with a renderer; -RenderOffscreen renders without a window.")));
		return Result;
	}
	if (!FMetaHumanSupportedRHI::IsSupported())
	{
		Result->Fail(MakeIdentityError(TEXT("Unsupported:RHI"),
			FString::Printf(TEXT("Frames cannot be tracked with the current RHI; tracking needs %s."), *FMetaHumanSupportedRHI::GetSupportedRHINames().ToString()),
			TEXT("Run the editor with a supported RHI, then retry.")));
		return Result;
	}
	if (!Identity->GetMetaHumanAuthoringObjectsPresent())
	{
		Result->Fail(MakeIdentityError(TEXT("InputUnavailable"),
			TEXT("The MetaHuman authoring objects are not present, so frames cannot be tracked."),
			TEXT("Enable the MetaHuman plugins' authoring content, then retry.")));
		return Result;
	}
	if (Identity->IsFrameTrackingPipelineProcessing())
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidState:TrackingAlreadyRunning"),
			TEXT("The identity is already running a frame tracking pipeline, and it supports only one at a time."),
			TEXT("Wait for the in-flight tracking to finish, then retry.")));
		return Result;
	}
	// A promoted frame takes its contour tracker from the pose, and tracking without one would dereference null.
	if (!Pose->IsDefaultTrackerValid())
	{
		Result->Fail(MakeIdentityError(TEXT("InvalidState:NoContourTracker"),
			FString::Printf(TEXT("The %s pose has no default contour tracker that can process, so its frames cannot be tracked."), *StaticEnum<EIdentityPoseType>()->GetNameStringByValue(static_cast<int64>(PoseType))),
			TEXT("Set a valid Default Tracker on the pose in the MetaHuman Identity asset editor, then retry.")));
		return Result;
	}

	// Promoting and tracking the frame is one undo step.
	const FScopedTransaction Transaction(UMetaHumanIdentity::IdentityTransactionContext, LOCTEXT("PromoteAndTrackCameraFrame", "Promote and Track Camera Frame"), Identity);
	Pose->Modify();

	int32 PromotedFrameIndex = INDEX_NONE;
	UMetaHumanIdentityPromotedFrame* PromotedFrame = Pose->AddNewPromotedFrame(PromotedFrameIndex);
	UMetaHumanIdentityCameraFrame* CameraFrame = Cast<UMetaHumanIdentityCameraFrame>(PromotedFrame);
	if (CameraFrame == nullptr)
	{
		Pose->RemovePromotedFrame(PromotedFrame);
		Result->Fail(MakeIdentityError(TEXT("FramePromotionFailed"),
			FString::Printf(TEXT("A camera frame could not be created on the %s pose."), *UMetaHumanIdentityPose::PoseTypeAsString(PoseType)),
			TEXT("Inspect the identity in the editor; this indicates the pose is misconfigured.")));
		return Result;
	}

	// As promoting the editor's current view does, locked so the view stays the one tracked.
	CameraFrame->ViewLocation = View.Location;
	CameraFrame->ViewRotation = View.Rotation;
	CameraFrame->LookAtLocation = View.Location + View.Rotation.Vector() * FVector::Dist(View.Location, MeshBounds.Origin);
	CameraFrame->CameraViewFOV = View.FieldOfView;
	CameraFrame->ViewMode = GetViewMode(View.Lighting);
	CameraFrame->FixedEV100 = View.EV100.GetValue();
	CameraFrame->bIsFrontView = bIsFrontView;
	CameraFrame->bUseToSolve = true;
	CameraFrame->SetNavigationLocked(true);

	// The frame's initial markers are the template mesh's curves seen from the camera, as the editor sets them up.
	const FLandmarkConfigIdentityHelper LandmarkConfigHelper;
	const FIntRect ViewRect(0, 0, UMetaHumanIdentityPromotedFrame::DefaultTrackerImageSize.X, UMetaHumanIdentityPromotedFrame::DefaultTrackerImageSize.Y);
	const FFrameTrackingContourData InitialMarkers = LandmarkConfigHelper.ProjectPromotedFrameCurvesOnTemplateMesh(CameraFrame->GetMinimalViewInfo(),
		FacePart->GetConformalVerticesWorldPos(PoseType), LandmarkConfigHelper.GetCurvePresetFromIdentityPose(PoseType), ViewRect);
	CameraFrame->InitializeMarkersFromParsedConfig(InitialMarkers, FMetaHumanContourDataVersion::GetContourDataVersionString());

	TArray<FColor> ImageSamples;
	FString RenderError;
	if (!RenderCameraFrame(TargetMesh, CameraFrame, ImageSamples, RenderError))
	{
		Pose->RemovePromotedFrame(CameraFrame);
		Result->Fail(RenderError);
		return Result;
	}

	FMetaHumanIdentityFrameResult FrameResult;
	FrameResult.FrameNumber = INDEX_NONE;
	FrameResult.PromotedFrameIndex = PromotedFrameIndex;
	FrameResult.CameraView = View;
	TrackPromotedFrameAndComplete(Result, Identity, Pose, CameraFrame, ImageSamples, UMetaHumanIdentityPromotedFrame::DefaultTrackerImageSize,
		FString(), bIsFrontView, Options, MoveTemp(FrameResult), TEXT("the camera frame"),
		TEXT("Pass a View from which the face of the mesh is seen clearly from the front and fills most of the frame, then retry."));
	return Result;
}

UMetaHumanIdentityMutationAsyncResult* UMetaHumanAnimatorScriptingSubsystem::ConformIdentityFace(UMetaHumanIdentity* Identity)
{
	FString ResolveError;
	UMetaHumanIdentityFace* Face = UE::MetaHumanAnimatorScripting::Private::ResolveFaceForMutation(Identity, ResolveError);
	if (Face == nullptr)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(ResolveError);
	}
	check(Identity);

	UMetaHumanIdentityMutationAsyncResult* Result = NewObject<UMetaHumanIdentityMutationAsyncResult>();
	Result->AttachIdentity(Identity);

	if (!Face->CanConform())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:NotReadyToConform"),
			TEXT("The face cannot be solved because its neutral pose has no promoted frame carrying valid tracked contour data."),
			TEXT("Call PromoteAndTrackFrame with a frame number supplied by the user, then retry.")));
		return Result;
	}

	Identity->Modify();

	const EIdentityErrorCode ConformResult = Face->Conform(EConformType::Solve);
	if (UE::MetaHumanAnimatorScripting::Private::IsIdentityStepFailure(ConformResult))
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("ConformFailed"),
			FString::Printf(TEXT("Fitting the template mesh to the tracked neutral frames failed. The solver reported '%s'."), *UE::MetaHumanAnimatorScripting::Private::GetIdentityErrorCodeName(ConformResult)),
			TEXT("Check that the tracked contours on the promoted frames follow the face, promote a clearer frame if they do not, then retry.")));
		return Result;
	}

	Identity->MarkPackageDirty();

	FMetaHumanIdentityMutationResult Value = UE::MetaHumanAnimatorScripting::Private::MakeMutationResult(Identity, Identity->GetPathName());
	Value.Warning = UE::MetaHumanAnimatorScripting::Private::MakeIdentityStepWarning(TEXT("The face solve"), ConformResult);

	Result->Complete(MoveTemp(Value));
	return Result;
}

UMetaHumanIdentityRigAsyncResult* UMetaHumanAnimatorScriptingSubsystem::GenerateIdentityRig(UMetaHumanIdentity* Identity)
{
	FString ResolveError;
	UMetaHumanIdentityFace* Face = UE::MetaHumanAnimatorScripting::Private::ResolveFaceForMutation(Identity, ResolveError);
	if (Face == nullptr)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanIdentityRigAsyncResult>(ResolveError);
	}
	check(Identity);

	UMetaHumanIdentityRigAsyncResult* Result = NewObject<UMetaHumanIdentityRigAsyncResult>();
	Result->AttachIdentity(Identity);

	if (Identity->IsAutoRiggingInProgress())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:AutoRiggingAlreadyRunning"),
			TEXT("A rig request for this identity is already in flight with the AutoRig service, and it supports only one at a time."),
			TEXT("Wait for the in-flight request to finish, then retry.")));
		return Result;
	}

	if (!Face->CanSubmitToAutorigging())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:NotConformed"),
			TEXT("The face has not been conformed, or its neutral pose has no valid source data, so there is no solved geometry to rig."),
			TEXT("Call ConformIdentityFace first, then retry.")));
		return Result;
	}

	Identity->Modify();

	// Bound before dispatch: CreateDNAForIdentity can fail its own validation and broadcast completion before it returns.
	Result->BeginWaitForAutoRig();

	// Rig type and expression refinement are deliberately not caller-controlled. The editor keeps both behind a disabled
	// CVar and submits JointsOnly without refinement, so this matches the shipped default rather than exposing a choice
	// whose cost lands on the user's cloud quota.
	// Log only: script and AI callers can't dismiss the engine's modal success and error dialogs.
	constexpr bool bLogOnly = true;
	constexpr bool bRefineExpressions = false;
	Identity->CreateDNAForIdentity(bLogOnly, EMetaHumanAutoRigType::JointsOnly, bRefineExpressions);

	return Result;
}

UMetaHumanIdentityMutationAsyncResult* UMetaHumanAnimatorScriptingSubsystem::FitIdentityTeeth(UMetaHumanIdentity* Identity)
{
	FString ResolveError;
	UMetaHumanIdentityFace* Face = UE::MetaHumanAnimatorScripting::Private::ResolveFaceForMutation(Identity, ResolveError);
	if (Face == nullptr)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanIdentityMutationAsyncResult>(ResolveError);
	}
	check(Identity);

	UMetaHumanIdentityMutationAsyncResult* Result = NewObject<UMetaHumanIdentityMutationAsyncResult>();
	Result->AttachIdentity(Identity);

	if (!Face->CanFitTeeth())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeCannotFitTeethError(Face));
		return Result;
	}

	Identity->Modify();

	FString TeethError;
	FString TeethWarning;
	if (!UE::MetaHumanAnimatorScripting::Private::TryFitTeeth(Face, TeethError, TeethWarning))
	{
		Result->Fail(TeethError);
		return Result;
	}

	Identity->MarkPackageDirty();

	FMetaHumanIdentityMutationResult Value = UE::MetaHumanAnimatorScripting::Private::MakeMutationResult(Identity, Identity->GetPathName());
	Value.Warning = MoveTemp(TeethWarning);

	Result->Complete(MoveTemp(Value));
	return Result;
}

UMetaHumanIdentityPreparationAsyncResult* UMetaHumanAnimatorScriptingSubsystem::PrepareIdentityForPerformance(UMetaHumanIdentity* Identity)
{
	FString ResolveError;
	UMetaHumanIdentityFace* Face = UE::MetaHumanAnimatorScripting::Private::ResolveFaceForMutation(Identity, ResolveError);
	if (Face == nullptr)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanIdentityPreparationAsyncResult>(ResolveError);
	}

	UMetaHumanIdentityPreparationAsyncResult* Result = NewObject<UMetaHumanIdentityPreparationAsyncResult>();
	Result->AttachIdentity(Identity);

	if (!Face->bIsAutoRigged || Face->RigComponent == nullptr)
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:NotAutoRigged"),
			TEXT("Predictive solver training needs a generated rig, and this identity has none."),
			TEXT("Call GenerateIdentityRig first, then retry.")));
		return Result;
	}

	// Training is refused rather than queued while the editor is already running or cancelling its own training task,
	// because the two would write the same solver buffers on the face.
	if (Face->IsAsyncPredictiveSolverTrainingActive() || Face->IsAsyncPredictiveSolverTrainingCancelling())
	{
		Result->Fail(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidState:TrainingAlreadyRunning"),
			TEXT("Predictive solver training is already running or cancelling for this identity."),
			TEXT("Wait for the in-flight training to finish, then retry.")));
		return Result;
	}

	Result->Start(Face);
	return Result;
}

FMetaHumanIdentityInspectionResult UMetaHumanAnimatorScriptingSubsystem::InspectIdentity(UMetaHumanIdentity* Identity)
{
	FMetaHumanIdentityInspectionResult Result;

	if (!IsValid(Identity))
	{
		// This verb returns its payload directly, so it has no async result to fail. A raised script error is what the
		// tool call machinery turns into the call's classified error, keeping the failure shape identical to the other
		// verbs even though the success shape differs.
		UKismetSystemLibrary::RaiseScriptError(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:Identity"),
			TEXT("Identity is null or pending destruction."),
			TEXT("Pass an existing MetaHuman Identity asset; this parameter is required.")));
		return Result;
	}
	const FString AccessError = UE::MetaHumanAnimatorScripting::Private::GetAssetAccessError(Identity, false);
	if (!AccessError.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(UE::MetaHumanAnimatorScripting::Private::MakeIdentityError(TEXT("InvalidParams:Identity"), AccessError,
			TEXT("Use an Identity the user can access, or ask the user which Identity to use.")));
		return Result;
	}

	Result.GateLedger = UE::MetaHumanAnimatorScripting::Private::BuildGateLedger(Identity);

	const UMetaHumanIdentityFace* Face = Identity->FindPartOfClass<UMetaHumanIdentityFace>();
	if (Face == nullptr)
	{
		// Not an error: an identity with no face part is a legitimate state, and the Components gate already reports it
		// along with the verb that fixes it. SourceKind stays None and Poses stays empty.
		return Result;
	}

	for (const UMetaHumanIdentityPose* Pose : Face->GetPoses())
	{
		if (Pose == nullptr)
		{
			continue;
		}

		FMetaHumanIdentityPoseSummary& Summary = Result.Poses.AddDefaulted_GetRef();
		Summary.PoseType = Pose->PoseType;
		Summary.PromotedFrameCount = Pose->PromotedFrames.Num();
		Summary.TrackedFrameCount = Pose->GetAllPromotedFramesWithValidContourData().Num();

		// The source is taken from the first pose that has capture data. Every pose on one face shares a source kind, so
		// the first one that can answer is authoritative and a pose still missing its capture data is skipped rather than
		// reported as Unknown.
		if (Result.SourceKind == EMetaHumanIdentitySourceKind::None)
		{
			if (const UCaptureData* CaptureData = Pose->GetCaptureData())
			{
				if (CaptureData->IsA<UFootageCaptureData>())
				{
					Result.SourceKind = EMetaHumanIdentitySourceKind::Footage;
				}
				else if (CaptureData->IsA<UMeshCaptureData>())
				{
					Result.SourceKind = EMetaHumanIdentitySourceKind::Mesh;
				}
				else
				{
					Result.SourceKind = EMetaHumanIdentitySourceKind::Unknown;
				}
			}
		}
	}

	return Result;
}

void UMetaHumanAnimatorScriptingSubsystem::RemovePart(UMetaHumanIdentity* Identity, EMetaHumanAnimatorIdentityPart Part)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	if (!ValidateAssetArgument(Identity, TEXT("Identity"), true))
	{
		return;
	}
	check(Identity);

	// The editor's parts tree and preview would keep the removed part.
	if (GEditor && GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(Identity, false))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("Identity"), FString::Printf(
			TEXT("Identity '%s' is open in its editor. Close the editor first."), *Identity->GetName()));
		return;
	}

	UMetaHumanIdentityPart* IdentityPart = Identity->FindPartOfClass(GetPartClass(Part));
	if (!IdentityPart)
	{
		const FString PartName = StaticEnum<EMetaHumanAnimatorIdentityPart>()->GetNameStringByValue(static_cast<int64>(Part));
		RaiseError(ErrorCode::NotFound, TEXT("Part"), FString::Printf(TEXT("Identity '%s' has no %s part."), *Identity->GetName(), *PartName));
		return;
	}

	// Work in flight on the Face uses it when it completes: the AutoRig service's reply applies its DNA to the Face, even
	// after the rig result was canceled.
	if (const UMetaHumanIdentityFace* Face = Cast<UMetaHumanIdentityFace>(IdentityPart))
	{
		const TCHAR* InFlight = Identity->IsAutoRiggingInProgress() ? TEXT("a GenerateIdentityRig request")
			: Identity->IsFrameTrackingPipelineProcessing() ? TEXT("frame tracking")
			: Face->IsAsyncPredictiveSolverTrainingActive() ? TEXT("PrepareIdentityForPerformance training")
			: Face->IsAsyncPredictiveSolverTrainingCancelling() ? TEXT("canceled PrepareIdentityForPerformance training, which is still finishing,")
			: Face->IsAsyncPredictiveSolverTrainingPending() ? TEXT("finished PrepareIdentityForPerformance training, whose results are still being applied,")
			: nullptr;
		if (InFlight)
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("Part"), FString::Printf(
				TEXT("The Face of Identity '%s' cannot be removed while %s is in flight on it. Wait for it to finish, then retry."), *Identity->GetName(), InFlight));
			return;
		}
	}

	const FScopedTransaction Transaction(UMetaHumanIdentity::IdentityTransactionContext, LOCTEXT("RemoveIdentityPart", "Remove Part from MetaHuman Identity"), Identity);
	Identity->Modify();
	Identity->Parts.Remove(IdentityPart);
	Identity->MarkPackageDirty();
}

void UMetaHumanAnimatorScriptingSubsystem::ResetTemplateMesh(UMetaHumanIdentity* Identity)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	if (!ValidateAssetArgument(Identity, TEXT("Identity"), true))
	{
		return;
	}

	UMetaHumanIdentityFace* Face = FindFace(Identity);
	if (!Face)
	{
		return;
	}

	// No transaction: undo would restore the Face's properties but not the template meshes, whose geometry the undo
	// system does not record (UDynamicMesh skips its mesh data while transacting).
	Face->Modify();
	// As the editor does: ResetTemplateMesh resets the template mesh's transform by the conformed state.
	Face->bIsConformed = false;
	Face->ResetTemplateMesh();
	Identity->MarkPackageDirty();
}

TArray<FMetaHumanIdentityMarkerCurve> UMetaHumanAnimatorScriptingSubsystem::GetMarkerCurves(UMetaHumanIdentity* Identity, EIdentityPoseType Pose, int32 FrameIndex)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	TArray<FMetaHumanIdentityMarkerCurve> Curves;
	UMetaHumanIdentityPromotedFrame* Frame = FindMarkerFrame(Identity, Pose, FrameIndex, false);
	if (!Frame)
	{
		return Curves;
	}

	UMetaHumanContourData* ContourData = Frame->ContourData;
	for (const TPair<FString, FTrackingContour>& Contour : ContourData->FrameTrackingContourData.TrackingContours)
	{
		FMetaHumanIdentityMarkerCurve& Curve = Curves.AddDefaulted_GetRef();
		Curve.Name = Contour.Key;
		Curve.bActive = Contour.Value.State.bActive;
		Curve.bVisible = Contour.Value.State.bVisible;
		Curve.StartKeyPoint = Contour.Value.StartPointName;
		Curve.EndKeyPoint = Contour.Value.EndPointName;
		Curve.bManuallyModified = ContourData->ManuallyModifiedCurves.Contains(Contour.Key);

		const TArray<FControlVertex> ControlVertices = ContourData->GetControlVerticesForCurve(Contour.Key);
		// A key point is a single point, whether it stands alone or ends curves.
		Curve.bIsKeyPoint = Contour.Value.DensePoints.Num() == 1;
		for (const FControlVertex& Vertex : ControlVertices)
		{
			Curve.ControlPoints.Add(Vertex.PointPosition);
		}
	}

	Curves.Sort([](const FMetaHumanIdentityMarkerCurve& A, const FMetaHumanIdentityMarkerCurve& B) { return A.Name < B.Name; });
	return Curves;
}

void UMetaHumanAnimatorScriptingSubsystem::SetMarkerCurveState(UMetaHumanIdentity* Identity, EIdentityPoseType Pose, int32 FrameIndex, const FString& CurveName, bool bActive, bool bVisible)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	UMetaHumanIdentityPromotedFrame* Frame = FindMarkerFrame(Identity, Pose, FrameIndex, true);
	FTrackingContour* Curve = Frame ? FindCurve(Frame, CurveName) : nullptr;
	if (!Curve)
	{
		return;
	}
	// As in the markers outliner, a key point that curves start or end at takes its state from them. A single-point
	// curve that no curve starts or ends at has its own state.
	const TMap<FString, FTrackingContour>& AllCurves = Frame->ContourData->FrameTrackingContourData.TrackingContours;
	const bool bIsLinkedKeyPoint = Curve->DensePoints.Num() == 1 && Algo::AnyOf(AllCurves, [&CurveName](const TPair<FString, FTrackingContour>& Other)
	{
		return Other.Value.StartPointName == CurveName || Other.Value.EndPointName == CurveName;
	});
	if (bIsLinkedKeyPoint)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("CurveName"), FString::Printf(
			TEXT("'%s' is a key point: its state follows the curves that start or end at it. Set the state of those curves instead."), *CurveName));
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetMarkerCurveState", "Edit Marker Curve State"));
	Frame->Modify();
	Frame->ContourData->Modify();

	Curve->State.bActive = bActive;
	Curve->State.bVisible = bVisible;

	const FString StartKeyPoint = Curve->StartPointName;
	const FString EndKeyPoint = Curve->EndPointName;
	TMap<FString, FTrackingContour>& Curves = Frame->ContourData->FrameTrackingContourData.TrackingContours;
	UpdateKeyPointState(Curves, StartKeyPoint);
	UpdateKeyPointState(Curves, EndKeyPoint);

	NotifyMarkersChanged(Frame);
	Identity->MarkPackageDirty();
}

void UMetaHumanAnimatorScriptingSubsystem::SetMarkerCurvePoints(UMetaHumanIdentity* Identity, EIdentityPoseType Pose, int32 FrameIndex, const FString& CurveName, const TArray<FVector2D>& Positions)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	UMetaHumanIdentityPromotedFrame* Frame = FindMarkerFrame(Identity, Pose, FrameIndex, true);
	if (!Frame || !FindCurve(Frame, CurveName))
	{
		return;
	}

	const TArray<FControlVertex> ControlVertices = Frame->ContourData->GetControlVerticesForCurve(CurveName);
	if (Positions.Num() != ControlVertices.Num())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Positions"), FString::Printf(
			TEXT("Curve '%s' has %d control points, but %d positions were passed. Pass one position per control point GetMarkerCurves lists."),
			*CurveName, ControlVertices.Num(), Positions.Num()));
		return;
	}

	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		if (!FMath::IsFinite(Positions[Index].X) || !FMath::IsFinite(Positions[Index].Y))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("Positions"), FString::Printf(TEXT("Position %d is not a finite number of pixels."), Index));
			return;
		}
	}

	TSharedPtr<FMetaHumanCurveDataController> Controller = Frame->GetCurveDataController();
	if (!Controller)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("FrameIndex"), TEXT("The promoted frame's markers cannot be edited."));
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetMarkerCurvePoints", "Move Marker Curve Points"));
	Frame->Modify();
	Frame->ContourData->Modify();

	// As dragging the points in the editor does.
	TSet<int32> MovedPointIds;
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		Controller->MoveSelectedPoint(Positions[Index], ControlVertices[Index].PointId);
		MovedPointIds.Add(ControlVertices[Index].PointId);
	}
	Controller->UpdateDensePointsAfterDragging(MovedPointIds);

	NotifyMarkersChanged(Frame);
	Identity->MarkPackageDirty();
}

#undef LOCTEXT_NAMESPACE
