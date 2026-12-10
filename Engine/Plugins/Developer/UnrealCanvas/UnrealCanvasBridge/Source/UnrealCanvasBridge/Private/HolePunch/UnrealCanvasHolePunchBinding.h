// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Hole-punch spike: feasibility test for "graph in WebUI, 3D rendered
// natively" (see scripts/holepunch_spike/README.md in the web frontend repo).

#pragma once

#include "CoreMinimal.h"
#include "HolePunch/UnrealCanvasPunchSyncGroup.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "WebJSFunction.h"
#include "UnrealCanvasHolePunchBinding.generated.h"

class FJsonObject;
class SWidget;

/** A key light in place of the asset viewer profile's, as the page's Lighting controls set it: its intensity, and its
 *  yaw and pitch in degrees, a rotator's, the way the light shines. */
struct FUnrealCanvasPunchKeyLight
{
	float Intensity = 0.0f;
	float Yaw = 0.0f;
	float Pitch = 0.0f;

	bool operator==(const FUnrealCanvasPunchKeyLight& Other) const
	{
		return Intensity == Other.Intensity && Yaw == Other.Yaw && Pitch == Other.Pitch;
	}
};

/** The page's light for 3D views (the app's viewer3DLight): a key light, and whether the floor shows. */
struct FUnrealCanvasPunchLight
{
	FUnrealCanvasPunchKeyLight Key;
	bool bFloor = true;

	bool operator==(const FUnrealCanvasPunchLight& Other) const
	{
		return Key == Other.Key && bFloor == Other.bFloor;
	}

	/** Obj's `light` ({"intensity","yaw","pitch","floor"?}), its numbers clamped to the Lighting controls' ranges: all
	 *  three numbers or none. */
	static TOptional<FUnrealCanvasPunchLight> Parse(const FJsonObject& Obj);
};

/** Latest hole-punch rect reported by the web UI. Coordinates are CSS pixels
 *  in the page's viewport space. They match the browser widget's Slate local
 *  units only at Application Scale 1; the panel converts them with Dpr. */
struct FUnrealCanvasHolePunchRect
{
	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Size = FVector2D::ZeroVector;
	float Dpr = 1.0f;
	int64 Seq = -1;
	bool bVisible = false;
	/** FPlatformTime::Seconds() at arrival, for cadence stats. */
	double ReceivedAt = 0.0;
	/** GFrameCounter at arrival: staleness must be measured in FRAMES as well
	 *  as wall-clock — a long synchronous game-thread task (urgent conversion)
	 *  starves both CEF dispatch and Slate paint together, and a wall-clock-
	 *  only guard would collapse the punch the moment painting resumes. */
	uint64 ReceivedFrame = 0;
	/** Page canvas background (probe `bg` field), so the preview viewport can
	 *  blend its square corners into the web canvas. */
	FLinearColor BgColor = FLinearColor(0.09f, 0.10f, 0.13f);
	bool bHasBg = false;
	/** Corner radius of a surface the punch covers to its edges, in CSS pixels (probe `radius`). The media tier
	 *  paints CornerColor outside it, so the square punch keeps the page's rounded corners. Zero: square. */
	float CornerRadius = 0.0f;
	/** What the page shows around the surface's corners (probe `cornerBg`). */
	FLinearColor CornerColor = FLinearColor::Transparent;
	bool bHasCornerColor = false;
	/** The page's boxes over the surface (a context menu, a dropdown, chrome floating over the canvas), as fractions
	 *  of its size (probe `covers`, sent in CSS pixels from its top left corner). The surface leaves them out, so
	 *  the page shows there (SUnrealCanvasPunchCutout). */
	TArray<FBox2f> Covers;
	/** Capability of the punched surface ("mesh" | "splat" | "uasset" | "video" | "live"),
	 *  from the page's data-*-native-view marker. Also picks which overlay tier
	 *  draws it — see FUnrealCanvasPunchMediaKinds. */
	FString View;
	/** OS path of the artifact behind the punched surface, from the
	 *  page's data-*-native-file marker. */
	FString File;
	/** Blob-store SHA-256 of the artifact (64 lowercase hex) — the conversion
	 *  cache key. Empty for non-blob files (pre-run uploads). */
	FString Hash;
	/** uasset views only: the artifact file behind the referenced asset — the
	 *  conversion-cache fallback when the /Game path doesn't exist here. */
	FString SrcFile;
	/** Target is the maximized viewer's media surface — gets the black-curtain
	 *  reveal instead of the graph-node thumbnail-during-motion fallback. */
	bool bMaximized = false;
	/** "Center mesh at ground" preference, mirrored as a display transform on
	 *  static meshes (presentation state — NOT part of the content signature). */
	bool bRecenter = false;
	/** Wipe only: the second clip or mesh (B), drawn right of the divider,
	 *  and its hash. Empty when the surface shows one. */
	FString File2;
	FString Hash2;
	/** Wipe only: divider position as a 0..1 fraction of the width. */
	float Wipe = 0.5f;
	/** Mesh content only: the web View picker's map view ("lit", "baseColor",
	 *  "uvChecker", ...; see UnrealCanvasPunchMeshViews). Presentation state, NOT
	 *  part of the content signature. */
	FString Mode;
	/** 3D content only: the node's camera mode, "orbit" or "fly". Empty from pages
	 *  that send none, which navigate as fly. Presentation state, NOT part of the
	 *  content signature. */
	FString Nav;
	/** Surfaces with the same non-empty key share one camera (a compare grid's
	 *  tiles, a split's panes). */
	FString Link;
	/** Caption drawn over the surface, where the page's own is under the punch. */
	FString Label;
	/** The surface's identity on the page (its data-*-native-key attribute): a media
	 *  transport command naming it reaches this surface's clip, and an extra surface
	 *  keeps its tiers by it (SurfaceSlot). Empty from a web build that sends none. */
	FString Key;
	/** Extra surfaces only: the slot (2 and up) whose tiers draw the surface, its 3D
	 *  viewport and its media tier, and which its sync group and slot content state
	 *  know it by (FUnrealCanvasPunchSurfaceSlots). 0 for the primary. */
	int32 SurfaceSlot = 0;
	/** Media only: plays on its own, looping and silent, as a page video with
	 *  autoplay, muted and loop does (a compare grid's tile). */
	bool bAutoplay = false;
	/** Media only: the page's zoom and pan of the picture, applied as translate
	 *  then scale from the surface's top left corner. ZoomOffset is CSS pixels
	 *  of the surface. Presentation state, not part of the content signature. */
	float ZoomScale = 1.0f;
	FVector2D ZoomOffset = FVector2D::ZeroVector;
	/** Media only: a Transform or Merge preview's plan (data-*-native-plan,
	 *  FUnrealCanvasPunchPlan): the output canvas the picture is placed in, and the
	 *  editing chrome. Empty for a plain video. Presentation state. */
	FString Plan;
	/** Media only: play only this window of the clip, in seconds, looping it.
	 *  Negative start: the whole clip. Negative end: to the clip's end. */
	double RangeStart = -1.0;
	double RangeEnd = -1.0;
	/** Media only: the sync group the clip plays in (data-*-native-group),
	 *  empty for none. Surfaces with the same group follow one clock
	 *  (FUnrealCanvasPunchSyncGroup), driven by MediaControl's group ops: they never
	 *  autoplay, are silent unless they carry a Volume, and ignore their own play,
	 *  pause and seek. A grouped clip ignores its trim window. Not part of the
	 *  content signature. */
	FString Group;
	/** Media only: the clip's time at group time 0, in seconds
	 *  (data-*-native-offset). Group time t shows it at t + Offset, held on
	 *  its first frame before its start and on its last past its end. */
	double Offset = 0.0;
	/** Media only, in a sync group: where a timeline puts the clip, in group seconds
	 *  (`"window":{"start":s,"end":s}`, both needed). Outside [WindowStart, WindowEnd) the
	 *  surface draws nothing and is silent. Inside it, group time t shows the clip at
	 *  t + Offset, so it plays from WindowStart + Offset, and it holds its last frame past
	 *  its end. The clip holds the group's clock only from
	 *  FUnrealCanvasPunchSyncGroup::WindowLeadSeconds before WindowStart until WindowEnd, and
	 *  the group is as long as its last window's end. A surface with a window draws no
	 *  background and no curtain of its own, so the surfaces under it show around its picture
	 *  and while it opens. Ignored outside a group. Not part of the content signature. */
	bool bHasWindow = false;
	double WindowStart = 0.0;
	double WindowEnd = 0.0;
	/** Media only: the picture's opacity, 0 to 1 (`"opacity"`: a number, or keys
	 *  `[[t, v], ...]` by clip-local seconds, which in a group are group seconds from
	 *  WindowStart, or from 0 without a window, and otherwise the clip's own time). Applied
	 *  every tick. 1 when absent. */
	FUnrealCanvasPunchKeyedValue Opacity;
	/** Media only, in a sync group: the clip's volume, 0 to 1 (`"volume"`, as opacity). Set,
	 *  the grouped clip is heard at it while inside its window (always, without one). Unset, a
	 *  grouped clip is silent. Ignored outside a group. */
	TOptional<FUnrealCanvasPunchKeyedValue> Volume;
	/** 3D content only: the camera the page keeps for this content (probe `cam`
	 *  field, from data-*-native-camera), which is the view its still shows.
	 *  The viewport frames the content from it when the content is shown, so
	 *  the view starts where the still is, across sessions too. */
	bool bHasCamera = false;
	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	FVector CameraLookAt = FVector::ZeroVector;
	/** 3D content only: the camera of the page's own view of this content while
	 *  it stands in for this one (probe `standInCam` field, from
	 *  data-*-native-stand-in-camera). Relative to the framing, as neither side
	 *  knows where the other puts the content or at what scale: from the center
	 *  of the content's bounds, in units of the view's first framing distance,
	 *  in Unreal's axes. The viewport goes on from it once the content is ready. */
	bool bHasStandInCamera = false;
	FVector StandInCameraLocation = FVector::ZeroVector;
	FVector StandInCameraLookAt = FVector::ZeroVector;
	/** 3D content only: the page's light (probe `light` field). Unset, the view
	 *  keeps the asset viewer profile's light. Presentation state, outside the
	 *  signature. */
	TOptional<FUnrealCanvasPunchLight> Light;
};

/**
 * Which slot's tiers draw each extra surface. A surface with a key keeps its slot while
 * the key stays in the list, wherever it moves in it, so the page can insert, drop and
 * reorder keyed surfaces without their clips reopening. One without a key, or a key
 * named twice, keeps the slot of its place in the list, as before. A slot the list stops
 * naming is held KeepSeconds, longer than its tiers keep a surface the list drops
 * (UUnrealCanvasHolePunchBinding::SurfaceGraceSeconds), so they have closed before
 * another surface takes it. A new surface takes the lowest free slot, so a list without
 * keys gets 2 + its place.
 */
class FUnrealCanvasPunchSurfaceSlots
{
public:
	/** Sets each surface's SurfaceSlot. Now is FPlatformTime::Seconds(). */
	void Assign(TArray<FUnrealCanvasHolePunchRect>& InSurfaces, double Now);

	static constexpr double KeepSeconds = 2.0;

private:
	struct FEntry
	{
		int32 Slot = 0;
		double LastNamedAt = 0.0;
	};

	/** By "key:<key>", or "place:<index>" for a surface that goes by its place. */
	TMap<FString, FEntry> Entries;
};

/** JS-callable receiver for per-frame rect updates from the web UI's
 *  holePunchProbe. Bound on the browser as `holepunch`, so page JS calls
 *  window.ue.holepunch.setrect('{"seq":0,"x":..,"y":..,"w":..,"h":..,"dpr":..,"vis":true}').
 *
 *  CEF dispatches bound-UObject calls on the game thread; the lock is
 *  belt-and-braces so the struct stays safe if that ever changes. */
DECLARE_DELEGATE_RetVal(FString, FUnrealCanvasHolePunchCaptureHandler);
/** Asks a tier for the picture it shows: it calls Done on the game thread with a JPEG data URL, "" for none. */
DECLARE_DELEGATE_OneParam(FUnrealCanvasHolePunchFrameHandler, TFunction<void(const FString&)> /*Done*/);
DECLARE_DELEGATE_RetVal_OneParam(FString, FUnrealCanvasHolePunchMediaControlHandler, const FString& /*CommandJson*/);

UCLASS()
class UUnrealCanvasHolePunchBinding : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void SetRect(const FString& RectJson);

	/** JS-callable: capture the punched viewport's UE render to a PNG.
	 *  Returns the saved file's absolute path ("" on failure) — resolves as a
	 *  promise on the page side. */
	UFUNCTION()
	FString Capture();

	/** JS-callable: the punched content's current picture as a JPEG data URL
	 *  ("" on failure), resolved when the tier's capture finishes: it is read
	 *  back and encoded off the game thread, so asking never stalls the editor.
	 *  The page gets a promise either way. The probe caches it as the
	 *  freeze-frame shown while the punch hides (canvas motion, DOM popups). */
	UFUNCTION()
	void GetFrame(FWebJSResponse Response);

	/** GetFrame for C++ callers: Done runs on the game thread with the still. */
	void RequestFrame(TFunction<void(const FString&)> Done);

	/** JS-callable: a still of 3D content no surface shows, as the punch would
	 *  first show it, for a card that has no picture of it yet. Takes the marker's
	 *  fields and the picture's size, `{"view","file","hash","src"?,"recenter"?,
	 *  "w"?,"h"?}`, and resolves once the content is converted and drawn to
	 *  `{"image":<JPEG data URL>,"camera":{"loc","rot","look"}}` (the camera as
	 *  GetContentState reports it), or `{"error":<reason>}`. See
	 *  UnrealCanvasPunchStill. Listed as the "stills" feature. */
	UFUNCTION()
	void RenderStill(const FString& RequestJson, FWebJSResponse Response);

	/** JS-callable: reframe the punch camera on its content — the web probe
	 *  routes a bare F keypress (cursor over the punch, not typing) here, so
	 *  refocusing doesn't require the viewport to hold keyboard focus. */
	UFUNCTION()
	void Focus();

	/** JS-callable capability handshake: JSON array of the punch view kinds
	 *  THIS build can resolve (registered conversion kinds + "uasset"). The
	 *  web emits punch markers — and suppresses its own viewers — only for
	 *  kinds listed here, so a stream without e.g. the GaussianSplat plugin
	 *  keeps its web splat viewer instead of a dead grey surface. */
	UFUNCTION()
	FString GetViewKinds();

	/** JS-callable capability handshake for file formats: JSON array of
	 *  "<kind>.<ext>" for every extension each conversion kind imports
	 *  ("mesh.glb", "mesh.fbx", "splat.ply"). The web punches a mesh or splat
	 *  only in a listed format, so a build that predates a format keeps the
	 *  web viewer for it rather than failing in the punch. */
	UFUNCTION()
	FString GetViewExtensions();

	/** JS-callable capability handshake for video codecs: JSON array of the
	 *  codecs Electra can decode for the punch's video tier ("h264"), or `null`
	 *  when Electra's decoder registry is not loaded and the answer is unknown.
	 */
	UFUNCTION()
	FString GetVideoDecoders();

	/** JS-callable capability handshake for punch features: JSON array with
	 *  "meshWipe" (a mesh marker's second artifact, drawn right of the divider),
	 *  "surfaces" (the rect's "extra" list, one 3D viewport each), "videoSurfaces"
	 *  (a video in the extra list plays in its own media tier, and a transport
	 *  command can name its surface by key), "videoZoom" (a video's zoom and
	 *  pan), "videoPlans" (a Transform or Merge preview's plan and trim
	 *  window), "videoBlend" (a Merge preview's blend mode), "videoPlanTurns"
	 *  (a crop plan's rotate and flip, the picture turned to fill the surface), "videoSync"
	 *  (video surfaces naming the same `group` play on one clock, with a
	 *  per-surface `offset`, driven by MediaControl's group ops),
	 *  "contentState" (GetContentState), "covers" (a surface's `covers`, the boxes
	 *  the page draws over it, left out of it), "liveSurfaces" (surfaces showing
	 *  the same live picture share one SharedMemoryMedia player, so each of them
	 *  gets its frames) and "videoTimeline" (a grouped video surface's `window`,
	 *  `opacity` and `volume`, surfaces stacked in list order over one rect, and
	 *  the group ops' `length` and `loop`, with `failed` and `failedKeys` in their
	 *  state; extra surfaces are matched to their tiers by key, so the page may
	 *  insert, remove and reorder keyed surfaces freely: each keeps its open clip
	 *  and its sync group state, and only its place in the stack follows the list,
	 *  FUnrealCanvasPunchSurfaceSlots), "stills" (RenderStill), "sceneCovers"
	 *  (covers are cut out of a 3D view too, and the pointer over one is the
	 *  page's, SUnrealCanvasPunchCutout), "conversionProgress"
	 *  (GetConversionProgress) and "surfaceContentState" (GetContentState's
	 *  `surfaces`). The web uses them only on a build that lists them. */
	UFUNCTION()
	FString GetPunchFeatures();

	/** JS-callable: the content state of the punch's targets, so the page can say
	 *  what a punch it is waiting on is doing (a mesh's first native view converts
	 *  it, seconds for a big one), and draw what Unreal could not. JSON
	 *  `{"view","file","hash","state","surfaces"}` naming the latest rect's
	 *  target, with `state` "ready" (the content-ready signature matches: loaded
	 *  and applied, a carried switch's held picture, or the placeholder a mesh
	 *  with no usable hash shows), "failed" (its latest attempt failed, see
	 *  SetContentFailedSignature; it wins over a carried readiness) or "pending".
	 *  `surfaces` holds one `{"view","file","hash","state"}` per extra surface
	 *  that names a view and a file, in the rect's order: "ready" when its slot
	 *  holds it ready, "failed" when a media tier gave up on its content and left
	 *  the surface to the page (SetSlotContentFailed), else "pending". A 3D
	 *  extra surface that failed reads "pending": it stays curtained, because
	 *  only a painted viewport ticks. "" with no target. A wipe's second side is
	 *  not reported. Ready 3D content also carries `camera`,
	 *  `{"loc":[x,y,z],"rot":[pitch,yaw,roll],"look":[x,y,z]}`, the slot-0
	 *  viewport's view: the page stores it with the still it takes of that view
	 *  and sends it back as the rect's `cam`. */
	UFUNCTION()
	FString GetContentState();

	/** JS-callable: where Unreal's conversion of an artifact stands, so a page that shows its own picture of the
	 *  content until Unreal can (a big mesh converts for tens of seconds) can say how far along it is. Takes
	 *  `{"view","hash"}` and returns `{"stage","ahead","elapsed","estimate"}`: `stage` "queued", "importing",
	 *  "cached" or "none" (not converting: never asked for, its conversion failed, or a view that is not a
	 *  conversion kind, such as "uasset", whose fallback artifact is asked about by its own kind), `ahead` the
	 *  conversions that run before a queued one, `elapsed` the seconds an import has run and `estimate` the seconds
	 *  the whole import is expected to take (0 when unknown). Listed as the "conversionProgress" feature. Game
	 *  thread. */
	UFUNCTION()
	FString GetConversionProgress(const FString& RequestJson);

	/** JS-callable capability handshake for mesh map views: JSON array of the
	 *  View picker ids this build draws natively ("lit" first). The web punches
	 *  a mesh in one of these views and draws any other view itself, so an
	 *  older build without this call keeps the web viewer for non-Lit views. */
	UFUNCTION()
	FString GetMeshViews();

	/** JS-callable transport for the media tier: the web video player's
	 *  controls drive the punched clip through this, so both hosts share one
	 *  player UI. Takes `{"op":"play"|"pause"|"state"}` or
	 *  `{"op":"seek","time":<seconds>}` and resolves to the resulting state
	 *  as JSON ("" when no media tier is bound). A command with `"key"` goes to
	 *  the surface the page gave that key, primary or extra, and gets "" when
	 *  no punched surface holds it now. Without one it goes to the primary.
	 *
	 *  A sync group (FUnrealCanvasHolePunchRect::Group) is driven as a whole, with no
	 *  key: `{"op":"group","group":<id>,"action":"play"|"pause"|"state"}` or
	 *  `{"op":"group","group":<id>,"action":"seek","time":<seconds>}` (a seek
	 *  keeps the play state). A play, pause or seek may also carry `"length":<seconds>`,
	 *  which fixes the group's length whatever its members say (0 goes back to
	 *  theirs), and `"loop":<bool>`: true (the default) wraps the clock to 0 at the
	 *  length, false stops it there, paused on the group's last moment, and a play
	 *  from there starts again from 0. Both are kept until a command changes them,
	 *  so a pause can carry them without changing anything else. Each answers with
	 *  the group's state:
	 *  `{"group","time","playing","running","length","ready","members":[...],"failedKeys":[...]}`,
	 *  where `playing` is the request and `running` whether the clock moves
	 *  (every member that matters now ready and parked), and each member is its
	 *  surface's own state with its `key`, `offset` and `failed` (true when its clip
	 *  will not open), primary first. `failedKeys` lists those members' keys. ""
	 *  when no punched surface names the group. A play, pause or seek for a group
	 *  the rect does not name yet applies to the group at once and is kept for
	 *  SurfaceGraceSeconds, so one sent just before the rect that names the group
	 *  still applies. Nothing is queued: a seek moves the clock where the last one
	 *  left it, and each member seeks to the clock's time once its last seek has
	 *  landed (a drag sends one per pointer move). */
	UFUNCTION()
	FString MediaControl(const FString& CommandJson);

	/** Installed by the viewport client that owns the render. */
	void SetCaptureHandler(FUnrealCanvasHolePunchCaptureHandler InHandler) { CaptureHandler = MoveTemp(InHandler); }
	void SetFrameHandler(FUnrealCanvasHolePunchFrameHandler InHandler) { FrameHandler = MoveTemp(InHandler); }

	/** The same channel for the 2D media tier (FUnrealCanvasPunchMediaKinds). Both
	 *  tiers bind at construction and GetFrame routes by the latest view kind —
	 *  a single slot would hand the probe the preview scene's void grey as the
	 *  freeze-frame for a video, so every canvas pan would blank the clip. */
	void SetMediaFrameHandler(FUnrealCanvasHolePunchFrameHandler InHandler) { MediaFrameHandler = MoveTemp(InHandler); }
	/** Slot 0 plays File, slot 1 plays File2 for a wipe, slot 2 and up play the
	 *  extra surface given that slot (FUnrealCanvasHolePunchRect::SurfaceSlot).
	 *  MediaControl sends a primary's command to slots 0 and 1 and answers with
	 *  slot 0's state, slot 1's under "b". */
	void SetMediaControlHandler(int32 Slot, FUnrealCanvasHolePunchMediaControlHandler InHandler)
	{
		if (Slot >= 0)
		{
			MediaControlHandlers.Add(Slot, MoveTemp(InHandler));
		}
	}

	/** The clock a grouped media tier follows: its group's, run up to now. False
	 *  when no surface names the group. Game thread, as the rest of the group. */
	bool GetGroupClock(const FString& Group, FUnrealCanvasPunchSyncGroup::FClock& Out);

	/** The group's clock as it stands, not run on: for a tier that does not follow
	 *  the group this tick. False when the group has not formed. */
	bool PeekGroupClock(const FString& Group, FUnrealCanvasPunchSyncGroup::FClock& Out) const;

	/** A grouped media tier's state for its group, every tick: its readiness and
	 *  length for the barrier, and whether it is parked on or moving with the
	 *  clock. `Slot` is the tier's (0 the primary, else its surface's SurfaceSlot). */
	void ReportGroupMember(const FString& Group, int32 Slot, const FUnrealCanvasPunchSyncGroup::FReport& Report);

	/** Forgets the slot's report in any group, if `Client` wrote it: the tier
	 *  closed, or its surface left the group. */
	void ForgetGroupMember(int32 Slot, uint64 Client);

	/** A video surface naming a sync group: its media slot, key, offset and window. */
	struct FGroupMember
	{
		int32 Slot = 0;
		FString Key;
		double Offset = 0.0;
		bool bHasWindow = false;
		double WindowStart = 0.0;
		double WindowEnd = 0.0;
	};
	using FGroupMembers = TArray<FGroupMember, TInlineAllocator<16>>;

	/** The video surfaces naming `Group` in the latest rect, the primary first. */
	FGroupMembers GetGroupMembers(const FString& Group) const;

	/** Fires (game thread, from SetRect) when the punched surface's content
	 *  identity (view|file|hash) changes. The viewport client processes
	 *  content HERE, not only in its widget Tick: a hidden punch widget never
	 *  ticks, and revealing requires content-ready — without this push path,
	 *  hidden + not-ready deadlocks until something forces the widget shown. */
	FSimpleMulticastDelegate OnContentChanged;

	/** Fires (game thread, from SetRect) when the primary rect's light changes. The editor ticks a viewport while it
	 *  throttles, as while a mouse button is held on the page's Lighting slider, only once it is invalidated, so the
	 *  viewport client applies the light here. */
	FSimpleMulticastDelegate OnLightChanged;

	/** Fires (game thread, from Focus) when the web asks to reframe. */
	FSimpleMulticastDelegate OnFocusRequested;

	/** FPlatformTime::Seconds() of the last successful capture — drives the
	 *  white capture-flash overlay (parity with the mesh viewer's feedback). */
	double GetLastCaptureAt() const { return LastCaptureAt; }

	/** FPlatformTime::Seconds() when bVisible last transitioned false→true —
	 *  drives the black-curtain fade-out (which also swallows the viewport's
	 *  first frame, sampled from a stale render target after a collapse). */
	double GetVisibleSinceAt() const { return VisibleSinceAt; }

	/** Content-ready channel: the viewport client marks the punch signature
	 *  (view|file|hash) whose content is loaded and applied. With the async
	 *  conversion cache, "punch visible" no longer implies "content shown" —
	 *  the curtain and the punch's visibility gate on this. */
	/** Neutral preview-void grey (Blender-style) shared by the punch viewport
	 *  background and the maximized curtain, and matched by hex (#3b3b3e) in
	 *  the web DOM base under the punch — silhouettes read better than on
	 *  black, and every layer of the transition agrees. */
	static FLinearColor PunchBackgroundColor() { return FLinearColor(0.0435f, 0.0435f, 0.0482f); }

	/** The open Unreal Canvas panel's binding, for the debug commands. A closed
	 *  panel's binding lingers until the next GC, so "any live object" is not
	 *  the same thing. Null when no panel is open. */
	static UUnrealCanvasHolePunchBinding* GetLive() { return LiveBinding.Get(); }

	/** The panel's web browser, for the debug commands that act on the page. */
	void SetBrowserWidget(const TSharedPtr<SWidget>& InBrowser) { BrowserWidget = InBrowser; }
	TSharedPtr<SWidget> GetBrowserWidget() const { return BrowserWidget.Pin(); }

	/** Called by the panel that owns this binding, on creation and teardown. */
	void MarkLive(bool bLive)
	{
		if (bLive)
		{
			LiveBinding = this;
		}
		else if (LiveBinding.Get() == this)
		{
			LiveBinding.Reset();
		}
	}

	/** How soon after `{"op":"carry"}` a rect must switch to one of its files
	 *  to count as that switch. The media tier accepts a slightly longer
	 *  window, so a switch treated as carried here is carried there too. */
	static constexpr double CarryAnnounceSeconds = 2.0;

	static FString MakeSignature(const FUnrealCanvasHolePunchRect& R)
	{
		return R.View + TEXT("|") + R.File + TEXT("|") + R.Hash;
	}

	/** Divider position of the current wipe: where the native grip left it
	 *  for this pair, else the web's. A mesh wipe's punch takes the pointer
	 *  (it orbits), so its divider is dragged in Slate rather than on the page. */
	float GetWipeFraction() const;
	void SetDraggedWipeFraction(float Fraction);

	/** Whether the latest rect is a wipe: a second file and no plan. A Merge
	 *  preview's second file is its foreground, which the plan picture draws. */
	bool ShowsWipe() const;

	/** A file the plan picture can show as a still (an image format). */
	static bool IsStillFile(const FString& File);

	/** A Merge preview whose foreground is a still: a plan with an image as its
	 *  second file. Slot 0's plan picture draws it, so slot 1 has no clip. A
	 *  wipe's second file plays in slot 1 whatever it is. */
	static bool HasStillForeground(const FUnrealCanvasHolePunchRect& R);

	/** An extra surface the rect stops naming stays this long before it goes:
	 *  a payload can drop it for a frame or two (a React remount). */
	static constexpr double SurfaceGraceSeconds = 1.0;

	/** Set in every media tier's slot client id, so a 3D client can tell a
	 *  media tier's write to its slot from another 3D client's. */
	static constexpr uint64 MediaClientBit = uint64(1) << 63;

	/** The client whose state a slot holds, or 0 when none does. */
	uint64 GetSlotHolder(int32 Slot) const;

	/** The slot-0 3D viewport's camera, published every tick: a mesh wipe's
	 *  slot-1 viewport copies it so both sides are seen from the same place. */
	struct FLeaderCamera
	{
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		/** The orbit pivot: a follower orbits around the same point as the camera it took. */
		FVector LookAt = FVector::ZeroVector;
		float FOV = 90.0f;
		bool bValid = false;
	};
	void SetLeaderCamera(const FLeaderCamera& Camera) { LeaderCamera = Camera; }
	const FLeaderCamera& GetLeaderCamera() const { return LeaderCamera; }

	/** The punched surfaces after the first, from the rect's "extra" list: a
	 *  compare grid's other tiles, a split's other pane, a face's other video
	 *  tiles. Each shows in its own 3D viewport or, for a video, its own media
	 *  tier (SUnrealCanvasHolePunchSurfaces). Same fields as the primary; Pos/Size
	 *  are CSS pixels and Dpr is the primary's. Surfaces that overlap (a timeline's
	 *  clips, all over one rect) stack in list order, the first at the bottom, over
	 *  the primary. Each carries the slot whose tiers draw it (SurfaceSlot). */
	TArray<FUnrealCanvasHolePunchRect> GetSurfaces() const;
	/** The extra surface given `Slot`, false when the rect names none there. */
	bool GetSurfaceInSlot(int32 Slot, FUnrealCanvasHolePunchRect& Out) const;
	/** GetSurfaceInSlot with its geometry delayed as GetDelayed delays the
	 *  primary's, so every surface moves in step with the page under it. */
	bool GetDelayedSurfaceInSlot(int32 Slot, float DelaySeconds, FUnrealCanvasHolePunchRect& Out) const;
	/** What a surface leaves out, as fractions of its size, its geometry delayed as GetDelayed delays the primary's:
	 *  the page's boxes over it (the rect's Covers), and the box of each extra surface over it whose content its tier
	 *  gave up on (IsSurfaceInSlotFailed), where the page draws that content itself. The page finds its covers at a few
	 *  points of a surface and can miss an overlap between them, and the collapsed surface no longer draws over this
	 *  one there. A timeline's track (a surface in a sync group, which the page's covers leave out of the other tracks)
	 *  counts only while it is drawn at the group's time. Slot 0 is the primary, under every extra surface; 2 and up
	 *  the extra surface given that slot. */
	TArray<FBox2f> GetDelayedCovers(int32 Slot, float DelaySeconds) const;

	/** Content state of the viewports after the punch's own (slot 1 a mesh
	 *  wipe's B side, 2+ the extra surfaces): each client reports the
	 *  signature it holds and whether it is ready, as slot 0 reports the
	 *  primary's, and reports not-ready the moment its signature changes. One
	 *  not ready for what the rect asks of it now is curtained, unless a media
	 *  tier gave up on that content (SetSlotContentFailed), and an extra
	 *  surface leaves the page the mouse. Game thread only. */
	void SetSlotContentState(int32 Slot, uint64 Client, const FString& Sig, bool bReady);
	/** The slot's media tier gave up on `Sig` (a clip that would not open, a live
	 *  picture with no frame from its sender), which leaves every extra surface
	 *  showing `Sig` and not ready to the page, as a failed primary is. The
	 *  failure outlasts the tier closing and reopening the surface (a remount gap,
	 *  F11, a move to another slot), as the primary's does, and ends only when a
	 *  slot that reported it shows `Sig`: another surface showing it says nothing
	 *  of a tier that dropped its player. Only a tier that ticks while collapsed
	 *  may report it, so a live picture still shows on its sender's first frame.
	 *  Game thread only. */
	void SetSlotContentFailed(int32 Slot, uint64 Client, const FString& Sig);
	/** Forgets the slot's state if `Client` wrote it: while F11 rebuilds the
	 *  panel, an old and a new client share a slot number for a moment. */
	void ClearSlotContentState(int32 Slot, uint64 Client);
	/** Whether the slot holds the extra surface given it, ready. */
	bool IsSurfaceInSlotReady(int32 Slot) const;
	/** Whether a media tier gave up on the content of the extra surface given the
	 *  slot (SetSlotContentFailed), and the slot does not hold it ready. */
	bool IsSurfaceInSlotFailed(int32 Slot) const;
	bool IsWipeContentReady() const;
	/** Whether `Client` wrote the slot's state last. A slot an extra surface
	 *  switches between a mesh and a video has two writers, and each puts its
	 *  state back when it finds the other's there. */
	bool IsSlotHeldBy(int32 Slot, uint64 Client) const;

	/** What a mesh wipe's B side shows: the rect's second artifact in place of
	 *  the first, and no content without one. B is always an artifact file, so
	 *  a "uasset" view (A names an Unreal asset) becomes the artifact's kind. */
	static FUnrealCanvasHolePunchRect WipeSideB(const FUnrealCanvasHolePunchRect& R);

	/** One camera per link key, published by whichever linked viewport moved
	 *  it last; the others take it as they draw. A link no rect has named for
	 *  a while is dropped, so reopening a compare frames afresh. Game thread only. */
	struct FLinkCamera
	{
		FLeaderCamera Camera;
		/** The publishing client's id: unique for the session, unlike an
		 *  address a later client can reuse. */
		uint64 Publisher = 0;
		uint64 Seq = 0;
		double LastNamedAt = 0.0;
	};
	void PublishLinkCamera(const FString& Link, const FLeaderCamera& Camera, uint64 Publisher);
	const FLinkCamera* FindLinkCamera(const FString& Link) const { return LinkCameras.Find(Link); }
	void SetContentReadySignature(const FString& Sig);

	/** Moves an existing content-ready state to `Sig` without restarting the
	 *  reveal: the media tier holding the old picture over a carried switch. */
	void KeepContentReady(const FString& Sig);
	void ClearContentReady();
	bool IsContentReadyForLatest() const;
	double GetContentReadyAt() const { return ContentReadyAt; }

	/** Failure channel: the signature whose latest attempt failed (conversion
	 *  failed, rejected enqueue, unknown view kind, transient import failed, a
	 *  clip that would not open), until its content becomes ready, the 3D tier
	 *  starts a new attempt at it, or another signature fails. The maximized
	 *  punch mounts BEFORE content-ready behind an opaque curtain: on a failure
	 *  it must UNMOUNT instead. A 3D view would trap the mouse over a grey
	 *  curtain (the web viewer beneath never receives another click), and a
	 *  clip's curtain would hide the page's own player. */
	void SetContentFailedSignature(const FString& Sig);
	/** The 3D tier started a new attempt at `Sig` (it resolves it again). A
	 *  content change alone is no attempt: the tier can come back to the same
	 *  target without one. The media tier leaves a clip's failure standing while
	 *  it reopens the clip, which it does on every remount gap, until a frame
	 *  shows. */
	void ClearContentFailedSignature(const FString& Sig);
	bool IsContentFailedForLatest() const;

	FUnrealCanvasHolePunchRect GetLatest() const;

	/** The rect as of `DelaySeconds` ago, interpolated in TIME between the
	 *  straddling ring entries. Wall-clock (not update-count) so the phase
	 *  compensation is invariant to editor fps — payload dispatch is
	 *  quantized to editor ticks, so at lower t.MaxFPS multiple updates land
	 *  per tick and any count-based delay would shrink in real terms.
	 *  Geometry is interpolated; flags (visibility, view, hash, bg) always
	 *  come from the LATEST entry so hides/content changes apply instantly.
	 *  Tuned live via `UnrealCanvas.HolePunch.DelaySeconds`. */
	FUnrealCanvasHolePunchRect GetDelayed(float DelaySeconds) const;

	/** Current value of the UnrealCanvas.HolePunch.DelaySeconds console variable. */
	static float GetConfiguredDelay();

private:
	/** `Current` with its geometry (and the page's boxes over it) taken `DelaySeconds` back through the ring:
	 *  `GeometryAt(Entry)` is that rect at a ring entry, null where the entry
	 *  lacks it. Caller holds Lock. */
	FUnrealCanvasHolePunchRect DelayGeometry(const FUnrealCanvasHolePunchRect& Current, float DelaySeconds,
		TFunctionRef<const FUnrealCanvasHolePunchRect*(int64 Entry)> GeometryAt) const;
	/** Drops link cameras no rect has named for PruneGraceSeconds: a payload
	 *  can drop a surface for a frame or two (a React remount) and bring it back. */
	void PruneLinkCameras();
	static constexpr double PruneGraceSeconds = 1.0;
	/** Whether slot `Slot` holds `Sig` and has it ready. */
	bool IsSlotReadyFor(int32 Slot, const FString& Sig) const;
	/** Whether a media tier gave up on `Sig` in an extra slot that has not shown it since. */
	bool IsSlotSigFailed(const FString& Sig) const;
	/** Drops the oldest failures past MaxSlotFailures, keeping any a surface still shows. */
	void PruneSlotFailures();
	/** The signature of the extra surface given `Slot`; false when the rect names none. */
	bool GetSurfaceSignatureInSlot(int32 Slot, FString& OutSig) const;
	/** Runs a command on the media tier of `Slot`; "" when none is bound. */
	FString RunMediaControl(int32 Slot, const FString& CommandJson) const;

	/** MediaControl's `{"op":"group"}`. */
	FString RunGroupControl(const FJsonObject& Command);

	/** The group's state for the web, each member's from its own tier. */
	FString GroupStateJson(const FString& Id, const FUnrealCanvasPunchSyncGroup& Group,
		const FUnrealCanvasPunchSyncGroup::FClock& Clock, const FGroupMembers& Members) const;

	/** Marks the groups the latest rect names, and drops those none has named
	 *  for SurfaceGraceSeconds. */
	void PruneSyncGroups();

	FUnrealCanvasPunchSyncGroup& FindOrAddSyncGroup(const FString& Id);

	/** Sync groups by id. Game thread only (the media tiers and CEF dispatch
	 *  both run there). */
	TMap<FString, FUnrealCanvasPunchSyncGroup> SyncGroups;

	mutable FCriticalSection Lock;
	FUnrealCanvasHolePunchRect Latest;
	FUnrealCanvasHolePunchCaptureHandler CaptureHandler;
	FUnrealCanvasHolePunchFrameHandler FrameHandler;
	FUnrealCanvasHolePunchFrameHandler MediaFrameHandler;
	TMap<int32, FUnrealCanvasHolePunchMediaControlHandler> MediaControlHandlers;
	double LastCaptureAt = 0.0;
	double VisibleSinceAt = 0.0;
	FString ContentReadySig;
	double ContentReadyAt = 0.0;

	/** Files of the last `{"op":"carry"}` and when it came. A rect switching to
	 *  one of them keeps the content-ready state: the media tier holds the old
	 *  picture up meanwhile, so there is nothing for the curtain to cover. Any
	 *  content change clears them, as the media tier clears its copy. */
	TArray<FString> CarryFiles;
	double CarryAt = 0.0;

	static inline TWeakObjectPtr<UUnrealCanvasHolePunchBinding> LiveBinding;
	TWeakPtr<SWidget> BrowserWidget;
	FString ContentFailedSig;

	/** The native grip's divider position, for the A|B pair it was dragged on. */
	float DraggedWipe = 0.5f;
	FString DraggedWipePair;
	/** Game thread only (both viewport clients tick there). */
	FLeaderCamera LeaderCamera;
	TMap<FString, FLinkCamera> LinkCameras;
	uint64 LinkCameraSeq = 0;
	TArray<FUnrealCanvasHolePunchRect> Surfaces;
	/** The extra surfaces' slots. Under Lock. */
	FUnrealCanvasPunchSurfaceSlots SurfaceSlots;
	struct FSlotContentState
	{
		uint64 Client = 0;
		FString Sig;
		bool bReady = false;
	};
	/** A signature a media tier gave up on in an extra slot (SetSlotContentFailed). */
	struct FSlotFailure
	{
		FString Sig;
		/** The slots that reported it failed and have not shown it since. */
		TArray<int32, TInlineAllocator<2>> Slots;
	};
	/** Oldest first. Kept apart from SlotContentStates, which a tier clears when it closes. Past MaxSlotFailures the
	 *  oldest no surface shows is dropped (PruneSlotFailures). Game thread only. */
	TArray<FSlotFailure> SlotFailures;
	static constexpr int32 MaxSlotFailures = 16;
	/** Content state of slots 1+, while their viewport clients live. */
	TMap<int32, FSlotContentState> SlotContentStates;

	/** Small ring of recent rects for the delay compensation, and the surfaces
	 *  that came with each. */
	static constexpr int32 RingSize = 8;
	FUnrealCanvasHolePunchRect Ring[RingSize];
	TArray<FUnrealCanvasHolePunchRect> SurfaceRing[RingSize];
	int64 WriteCount = 0;

	// Receive-cadence instrumentation: logs avg Hz every LogEveryN frames so
	// it can be compared against the probe's JS-side sendHz (queuing in the
	// CEF IPC hop shows up as a gap between the two).
	double CadenceWindowStart = 0.0;
	int32 CadenceCount = 0;
	static constexpr int32 LogEveryN = 300;
};
