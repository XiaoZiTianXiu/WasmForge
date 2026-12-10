// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/CurveSequence.h"
#include "CoreMinimal.h"
#include "UnrealCanvasLiveMediaBudget.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasResultPresentation.h"
#include "Styling/SlateColor.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SUnrealCanvasSceneViewport;

/** What the widget is doing, which is also what it says when it has no pixels to show. */
enum class EUnrealCanvasScenePreviewState : uint8
{
	/** Holds no slot and has resolved nothing. */
	Idle,
	/** Slot held, a conversion is queued or in flight; the cache will call back. */
	Converting,
	/** A handler is showing the asset. */
	Ready,
	/** Converted or loaded and still could not be shown -- import failure, or a class no handler takes. */
	Failed,
	/** Nothing at that path. Apart from `Failed` for the same reason the video preview keeps them
	 *  apart: one sends you to look at the importer, the other at storage. */
	Missing,
	/**
	 * The result has no content hash, and this kind cannot preview an unhashed file.
	 *
	 * Its own state rather than a flavour of `Failed` because nothing is broken: the conversion cache
	 * is addressed by hash, so a result that cannot name one has no entry to mount and never will.
	 * Guessing a key here would name some other artifact's entry and show the wrong asset with total
	 * confidence, which is the one outcome worse than an empty tile.
	 */
	NoHash,
	/** The live-media pool is full of viewers that outrank this one. */
	NoSlot,
};

/**
 * Shows a 3D result -- static mesh, skeletal mesh, Gaussian splat -- in a real preview viewport.
 *
 * One widget for every place a 3D result appears: node tile, details panel, face tile, maximized
 * view. The only differences are the size it is given, the priority it claims, and whether the mouse
 * belongs to it or to the graph behind it. Same rule the image and video previews follow.
 *
 * Three things are worth knowing before reading the code.
 *
 * **It never routes on node kind, or even on file extension past the front door.** The extension
 * picks a *conversion* kind (which importer runs); what is actually on screen is decided by the class
 * the import produced, asked of the handlers in `FUnrealCanvasSceneContentRegistry`. A skinned glTF and a
 * static one are the same node kind and the same extension, and only the import result tells them
 * apart -- so anything that branched earlier than the import would get one of them wrong.
 *
 * **A viewport is expensive, so it competes.** Every instance is an `IUnrealCanvasLiveMediaClient` in the
 * same pool as the video previews, reporting `mesh` or `splat`. The pool is shared across viewer
 * kinds on purpose: a canvas with six videos and three splats can afford neither all nine nor a
 * per-family quota that lets each family reach its own limit independently.
 *
 * **The scene is built lazily and destroyed on revocation.** The `FAdvancedPreviewScene` and its
 * viewport client only exist while this widget holds a slot and has something to show; losing the
 * slot tears them down rather than merely hiding them, because a hidden preview scene still costs a
 * scene.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasScenePreview
	: public SCompoundWidget
	, public IUnrealCanvasLiveMediaClient
	, public IUnrealCanvasNavigablePreview
	, public IUnrealCanvasPreviewControls
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasScenePreview)
		: _MaxDim(0)
		, _BasePriority(0)
		, _AllowNavigation(false)
	{}
		/** Absolute path of the result file -- `.glb`, `.ply`, `.spz`. */
		SLATE_ARGUMENT(FString, FilePath)

		/**
		 * Content hash of that file: the key the conversion cache converts and mounts under.
		 *
		 * Required for anything the cache stores. Empty is a legitimate answer for a file that is not in
		 * the blob store, and the widget says so (`NoHash`) rather than converting under a guessed key.
		 */
		SLATE_ARGUMENT(FString, ContentHash)

		/** Node whose result this is, for the live-media report. Identity only, never behaviour. */
		SLATE_ARGUMENT(FString, NodeId)

		/** `{canvas}/{node}/{version}` -- where a captured thumbnail is filed. Empty disables capture. */
		SLATE_ARGUMENT(FString, CacheEntry)

		/** Longest edge this will be drawn at; 0 means "as large as it gets". Advisory -- it feeds the
		 *  decision to show in-viewport controls, which need room to aim at. */
		SLATE_ARGUMENT(int32, MaxDim)

		/** Standing rank in the live-media pool. A node tile leaves it at 0; a details panel or a
		 *  maximized view passes something higher so a hovered tile cannot evict it. */
		SLATE_ARGUMENT(int32, BasePriority)

		/**
		 * Added to the rank, re-read every time the pool decides -- what a host binds to "the user is
		 * looking at this node".
		 *
		 * Separate from BasePriority because they change on different clocks: the base is a property of
		 * the hole this viewer was built into and never moves, while this answers differently from one
		 * frame to the next without the widget being rebuilt.
		 */
		SLATE_ATTRIBUTE(int32, PriorityBonus)

		/**
		 * Whether the mouse belongs to this viewport.
		 *
		 * Off in a node tile, and it has to be: inside the graph a drag moves the node and the wheel is
		 * the canvas zoom, so a tile that quietly ate either would break the canvas. Off does not mean
		 * frozen -- the viewport still renders, it just is not hit-testable.
		 */
		SLATE_ARGUMENT(bool, AllowNavigation)

		/**
		 * Builds the still to draw in this viewer's place while the pool has refused it. Called only if
		 * that ever happens, and only until it gives a settled answer; unset, or answering with no
		 * widget, leaves the caption to stand alone. See UnrealCanvasResultPresentation::MakeSlotStandInFactory
		 * for why it is a closure and FUnrealCanvasStandIn for why the answer can be "not yet".
		 */
		SLATE_ARGUMENT(FUnrealCanvasStandInFactory, StandInFactory)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Out of line: it hands the slot back and unsubscribes from the cache. */
	virtual ~SUnrealCanvasScenePreview() override;

	//~ SWidget
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	//~ IUnrealCanvasLiveMediaClient
	virtual int32 GetLiveMediaPriority() const override;
	virtual void OnLiveMediaRevoked() override;
	virtual FUnrealCanvasLiveMediaReport ReportLiveMedia() const override;

	/** State, for tests: "the mesh appeared" is only a meaningful assertion if a test can tell it apart
	 *  from "it is still converting" and from "the budget said no". */
	EUnrealCanvasScenePreviewState GetState() const { return State; }

	/** The conversion kind the extension resolved to ("mesh", "splat"), or empty when none did. */
	const FString& GetContentKind() const { return Kind; }

	/** Long object path of what is on screen, or empty. The one string that proves a *specific* asset
	 *  is mounted rather than merely something. */
	const FString& GetShownAssetPath() const { return ShownAssetPath; }

	bool IsShowingContent() const;

	/** Reframe on the content -- what F and the host's reset call. */
	void FrameContent();

	//~ IUnrealCanvasNavigablePreview
	/**
	 * Zoom relative to the framed distance, as the image viewer reports it relative to fit -- so the
	 * header's one readout means the same thing over a picture and over a mesh, including the word
	 * "Fit" itself at the framed pose. Empty only when there is no content to be positioned against.
	 */
	virtual FText GetNavigationStatus() const override;
	virtual void ResetNavigation() override;

	/** Off the framed pose. See the impl: it is the one place that decides what "default" means for a
	 *  scene, and both the header's way-back button and the carried camera are asked of it. */
	virtual bool HasNavigationState() const override;

	virtual FUnrealCanvasNavigationState SaveNavigation() const override;
	virtual bool RestoreNavigation(const FUnrealCanvasNavigationState& InState) override;

	/** Centre the content on the origin with its base at Z=0. Presentation, applied instantly, no
	 *  re-import and no camera change. */
	void SetRecentered(bool bInRecentered);
	bool IsRecentered() const { return bRecentered; }

	/**
	 * Key-light intensity, direction (yaw) and elevation (pitch), on the preview scene's own light.
	 *
	 * Deliberately the same three knobs, the same ranges and the same words as the hole-punch viewport's
	 * "Key Light" section (`UnrealCanvasHolePunchViewport.cpp`), which shipped these first. Two 3D previews in
	 * one product that light their subject differently, or name the same control two things, is worse
	 * than either choice on its own -- and a first pass here offered pitch alone, over half the range,
	 * having reasoned that camera orbit made yaw redundant. It is not: orbiting moves the eye and the key
	 * light with it, so the relationship the user is trying to change is the one thing orbit cannot.
	 *
	 * Stored here as well as pushed at the scene because `FPreviewScene` has setters and no getters, and
	 * a control that cannot read its value back needs a copy somewhere regardless -- better one, owned by
	 * the thing on screen.
	 *
	 * `Default*` is seeded from the scene's actual light rather than from invented constants, so the
	 * reset affordance returns to the PROFILE's lighting and "differs from default" is true only when the
	 * user has genuinely moved something.
	 */
	/**
	 * Write what is on screen as this version's thumbnail.
	 *
	 * The node body of a mesh or a splat shows a STILL when one exists, and until now the only stills
	 * were ones the web UI captured -- nothing server-side can render a `.glb`, so a result generated in
	 * this editor had no picture and never would. This is that capture: the user orbits to an angle that
	 * says what the thing is, and the node keeps it.
	 *
	 * Returns false, with a reason, when there is nothing to capture or nowhere to put it.
	 */
	bool CaptureThumbnail(FText& OutError);

	/** Whether CaptureThumbnail could do anything -- content on screen and an entry to file it under. */
	bool CanCaptureThumbnail() const;

	/**
	 * Wash the viewer white (or red) for a moment, to say a picture was taken.
	 *
	 * Public so a host that captures by some other route can acknowledge it the same way; `CaptureThumbnail`
	 * already calls it, so the ordinary path needs nothing.
	 */
	void FlashCapture(bool bSuccess);

	/**
	 * Whether fly speed scales with the distance to the subject. On by default.
	 *
	 * A preview scene has no fixed scale -- a 3cm ring and a 40m building are framed identically -- so one
	 * constant speed cannot serve both. See the client override for why this is per-viewport rather than
	 * the engine's global preference, and how the stock toolbar's checkbox is still obeyed.
	 */
	void SetDistanceScaledCameraSpeed(bool bIn);
	bool IsDistanceScaledCameraSpeed() const;

	void SetLightIntensity(float Intensity);
	float GetLightIntensity() const { return LightIntensity; }
	float GetDefaultLightIntensity() const { return DefaultLightIntensity; }

	void SetLightYaw(float Degrees);
	float GetLightYaw() const { return LightYaw; }
	float GetDefaultLightYaw() const { return DefaultLightYaw; }

	void SetLightPitch(float Degrees);
	float GetLightPitch() const { return LightPitch; }
	float GetDefaultLightPitch() const { return DefaultLightPitch; }

	/** True when what is showing has a skeleton, so a host can offer the skeleton controls. */
	bool SupportsSkeletonControls() const;

	void SetShowMesh(bool bShow);

	/** Draw the bone overlay over the scene. Foreground-drawn, so bones read through the surface and
	 *  the two toggles are independent rather than a three-way mode. */
	void SetShowSkeleton(bool bShow);

	/** Both read through to the *content* when something is showing, and only fall back to this
	 *  widget's flag before anything resolves -- see the impls. They are what the control bar
	 *  publishes as `checked`, so answering from the flag would make every gate on these toggles
	 *  assert that the setter assigned its own member. */
	bool IsShowingMesh() const;
	bool IsShowingSkeleton() const;

	//~ IUnrealCanvasPreviewControls
	virtual TArray<FUnrealCanvasPreviewControl> GetPreviewControls() override;

private:
	/** Resolves the artifact and, on a hit, builds the viewport. Idempotent; re-entered from Tick. */
	void EnsureResolved();

	/** Builds the viewport widget and its scene on first use. */
	void EnsureViewport();

	/** Drops the viewport, the scene and the slot. Keeps the path so a later request can reopen. */
	void Teardown(EUnrealCanvasScenePreviewState NewState);

	/** The cache finished a conversion. Applies it when it is the one this widget is waiting for. */
	void HandleCacheEntryReady(const FString& Key, bool bSuccess, const struct FSoftObjectPath& Primary);

	/** Loads and shows an asset by object path. False when it will never work for this request. */
	bool ShowAssetAt(const struct FSoftObjectPath& Primary);

	/**
	 * Builds the stand-in still, the first time this viewer is refused a slot.
	 *
	 * Deferred to the refusal rather than done at construction because the resolve parses the version
	 * entry and spills a jpeg the first time it is asked, and most viewers are never refused -- a
	 * canvas that fits under the cap should not pay for a fallback it will not draw.
	 *
	 * Idempotent, and called from the same once-a-second retry that asks the pool again, so a still
	 * that has to be fetched from the server first is picked up without a second clock.
	 */
	void EnsureStandIn();

	/** The body of CaptureThumbnail. Separated so the flash wraps every exit -- see the caller. */
	bool CaptureThumbnailInternal(FText& OutError);

	FText GetStatusText() const;
	EVisibility GetStatusVisibility() const;
	EVisibility GetStandInVisibility() const;
	EVisibility GetFlashVisibility() const;
	FSlateColor GetFlashColor() const;

	FString FilePath;
	FString ContentHash;
	FString NodeId;
	int32 MaxDim = 0;
	int32 BasePriority = 0;
	TAttribute<int32> PriorityBonus;
	bool bAllowNavigation = false;

	FUnrealCanvasStandInFactory StandInFactory;

	/** Holds the stand-in still once built. Empty until the first refusal, and empty forever after it
	 *  if the result recorded no poster frame. */
	TSharedPtr<class SBox> StandInHost;

	/** Whether `StandInFactory` has given a settled answer. Separate from "is there a widget", so a
	 *  result with no recorded still is asked for once rather than on every retry -- and the retry is
	 *  once a second, for as long as the tile is on screen. Stays false while the factory reports
	 *  pending, which is how a poster frame being converted server-side gets a second chance. */
	bool bStandInResolved = false;

	/** Whether that run produced something. What suppresses the caption. */
	bool bHasStandIn = false;

	/** Conversion kind and recipe resolved from the extension, cached because both are needed on the
	 *  callback path where the extension is no longer at hand. */
	FString Kind;
	FString Recipe;

	EUnrealCanvasScenePreviewState State = EUnrealCanvasScenePreviewState::Idle;

	/** The cache key this widget is waiting on, empty when it is not waiting. */
	FString PendingKey;

	FString ShownAssetPath;

	/**
	 * One heal attempt, ever, for this widget.
	 *
	 * A cache hit whose package fails to load is almost always an entry written by a newer engine --
	 * the one direction UE cannot read -- so dropping it and re-converting fixes it. But if the second
	 * attempt fails too, the fault is not the entry, and a widget that re-drops it every tick would
	 * spend the session deleting and re-importing the same file.
	 */
	bool bHealed = false;

	bool bRecentered = false;

	/** Seeded from the preview scene's own directional light on first build (see SeedLightingFromScene),
	 *  so opening a mesh and touching nothing looks exactly as it did before these controls existed. */
	/** Where a captured thumbnail is filed; empty when this result has no version to hang one on. */
	FString CacheEntry;

	float LightIntensity = 1.f;
	float LightYaw = 0.f;
	float LightPitch = -45.f;
	float DefaultLightIntensity = 1.f;
	float DefaultLightYaw = 0.f;
	float DefaultLightPitch = -45.f;

	/** True once the values above came from a real scene; until then they are placeholders. */
	bool bLightingSeeded = false;

	/** Read the scene's key light into the values above, once, the first time a scene exists. */
	void SeedLightingFromScene();

	/** Push yaw+pitch at the scene as one rotation, since they are one property there. */
	void ApplyLightDirection();
	bool bShowMesh = true;
	bool bShowSkeleton = false;

	/** The widget's copy, re-pushed whenever a client is (re)built -- so it has to track the client's
	 *  answer rather than only the user's last press. Mutable because the read is what refreshes it; see
	 *  IsDistanceScaledCameraSpeed for what goes wrong when it drifts. */
	mutable bool bDistanceScaledCameraSpeed = true;

	/** The capture acknowledgement. Idle when not playing, which is also what collapses the overlay. */
	FCurveSequence FlashCurve;
	bool bFlashFailed = false;

	/**
	 * A camera handed to this widget before it had a camera to hand it to.
	 *
	 * `RestoreNavigation` is called the moment the host builds this widget, which is one frame after a
	 * version step and many seconds before an import finishes -- so the state has to wait somewhere.
	 * `EnsureViewport` drains it. Held as the opaque carrier rather than as a decoded orbit so the
	 * decode lives in exactly one place.
	 */
	FUnrealCanvasNavigationState PendingNavigation;

	/** Next time it is worth asking the budget again after a refusal. */
	double NextSlotRetryTime = 0.0;

	FDelegateHandle EntryReadyHandle;

	/** Filled while a slot is held and something resolved. Null otherwise -- see the class comment. */
	TSharedPtr<SUnrealCanvasSceneViewport> Viewport;

	/** The hole the viewport goes in, so it can be filled and emptied without rebuilding the overlay. */
	TSharedPtr<SBox> ViewportHost;
};
