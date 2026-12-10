// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasImageLoadQueue.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "Widgets/SCompoundWidget.h"

struct FSlateDynamicImageBrush;

/**
 * Shows an image result from disk, aspect-preserved, decoded off the game thread.
 *
 * One widget for every place an image appears -- node tile, details panel, versions strip,
 * maximized view -- differing only in the `MaxDim` each asks for. That is the project's
 * "components are composable" rule: a viewer that works in one slot mounts in all of them.
 *
 * Loading is asynchronous on purpose. A canvas opening with fifty image nodes would otherwise
 * decode fifty files on the game thread before the first frame, which is exactly the kind of hitch
 * the web UI does not have (a browser decodes off-thread by construction) and which the native UI
 * cannot afford to introduce.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasImagePreview : public SCompoundWidget, public IUnrealCanvasNavigablePreview
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasImagePreview)
		: _MaxDim(0)
		, _ShowErrors(true)
		, _AllowZoomPan(false)
	{}
		/** Absolute path of the image result. */
		SLATE_ARGUMENT(FString, FilePath)

		/** Longest edge this will be drawn at; 0 means full resolution. */
		SLATE_ARGUMENT(int32, MaxDim)

		/** Whether a failure explains itself in place. Off for small tiles where the text would not
		 *  fit and the node body says it better. */
		SLATE_ARGUMENT(bool, ShowErrors)

		/** Whether the wheel zooms and a drag pans. Off in a node tile, where both gestures belong to
		 *  the graph panel; on in the maximized view, which exists to inspect the picture. */
		SLATE_ARGUMENT(bool, AllowZoomPan)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/**
	 * Paints, and stamps the frame it painted on so the load queue knows this tile is in front of
	 * the user.
	 *
	 * Overridden for the stamp alone -- the drawing is entirely the base class's. Slate arranges and
	 * paints only what is visible and unculled, and SGraphPanel culls off-screen nodes out of
	 * `GetVisibleChildren`, so this one line is the whole of "what is the user looking at": no
	 * viewport rect to intersect, no container to recurse into, and it covers face tiles and summary
	 * cells for free. The web had to compute the same thing explicitly.
	 */
	virtual int32 OnPaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

	/** Points the widget at a different file. A load already in flight is discarded, not awaited. */
	void SetFile(const FString& InAbsolutePath, int32 InMaxDim);

	const FString& GetFilePath() const { return FilePath; }

	/** True between the request and its answer. Exposed for tests: "the thumbnail painted" is only a
	 *  meaningful assertion if a test can tell it apart from "the thumbnail has not arrived yet". */
	bool IsLoading() const { return bLoading; }

	/** True once pixels are on screen. */
	bool HasImage() const;

	/** Why the last load failed, or empty. */
	const FString& GetLoadError() const { return LoadError; }

	/**
	 * How much bigger than fit-to-window the picture is currently drawn: 1 is fit, 2 is twice fit.
	 *
	 * Relative to fit rather than to the source's pixels because fit is the state the user can see
	 * and the widget can restore; a percentage of native resolution would also be a lie whenever a
	 * mip is standing in for the source. Always 1 when zoom is not allowed.
	 */
	float GetZoom() const;

	/** "Fit" at 1, otherwise a percentage. Empty when this preview cannot be navigated at all, so a
	 *  host does not draw a zoom readout over a tile that has no zoom. */
	virtual FText GetNavigationStatus() const override;

	/** Back to fit-to-window, centred. */
	virtual void ResetNavigation() override;

	/** Off fit. Overridden rather than left to the default because the host reads it every frame from a
	 *  visibility attribute, and the default answers by building a throwaway JSON object. */
	virtual bool HasNavigationState() const override;

	/** Zoom + pan, so a host can move the view onto the viewer that replaces this one across a version
	 *  step. Nothing at fit -- see the impl for why saying nothing beats saying "default". */
	virtual FUnrealCanvasNavigationState SaveNavigation() const override;
	virtual bool RestoreNavigation(const FUnrealCanvasNavigationState& State) override;

private:
	void BeginLoad();

	/** Push a restored view into the leaf once one exists. */
	void ApplyPendingView();

	/** Game-thread completion, reached only for a request this widget has not cancelled -- cancelling
	 *  the ticket is what stops a decode for a file it has since moved off from landing. */
	void FinishLoad(TSharedPtr<FSlateDynamicImageBrush> Brush, const FString& Error);

	void RebuildContent();

	FString FilePath;
	int32 MaxDim = 0;
	bool bShowErrors = true;
	bool bAllowZoomPan = false;

	/** The zoomable leaf, when zoom is allowed. Held so the accessors above can ask it, and so
	 *  reloading a file can reset the view rather than leaving the new picture at the old pan. */
	TSharedPtr<class SUnrealCanvasFittedImage> FittedImage;

	/**
	 * A restored view waiting for a leaf to apply it to.
	 *
	 * `RestoreNavigation` runs the frame the host builds this widget; the leaf appears only when the
	 * decode finishes, which is several frames later at best and never on a missing blob. Set-ness of
	 * the zoom is what marks the whole pair as pending.
	 */
	TOptional<float> PendingZoom;
	FVector2f PendingPanFraction = FVector2f::ZeroVector;

	bool bLoading = false;
	FString LoadError;

	TSharedPtr<FSlateDynamicImageBrush> Brush;

	/**
	 * How badly this tile wants its turn, kept current by `OnPaint` and read by the queue when it
	 * picks what to decode next. Shared with every request this widget has outstanding.
	 *
	 * Seeded at construct with the current frame rather than with zero: a widget built this frame has
	 * not painted yet, and ranking it below one that painted a thousand frames ago and has since been
	 * culled would decode the canvas the user has just left before the one they are opening.
	 */
	FUnrealCanvasImageLoadPriorityRef LoadPriority = MakeShared<FUnrealCanvasImageLoadPriority>();

	/** The outstanding queue request, cancelled when this widget is pointed at another file. */
	uint64 LoadTicket = 0;
};
