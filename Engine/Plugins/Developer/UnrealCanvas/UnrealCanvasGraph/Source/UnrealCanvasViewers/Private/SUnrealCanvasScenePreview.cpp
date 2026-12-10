// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasScenePreview.h"

#include "AdvancedPreviewScene.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Components/DirectionalLightComponent.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "Engine/World.h"
#include "UnrealCanvasSceneContent.h"
#include "UnrealCanvasViewersModule.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ImageUtils.h"
#include "UnrealCanvasResultCache.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SCommonEditorViewportToolbarBase.h"
#include "SEditorViewport.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Slate/SceneViewport.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasScenePreview"

namespace UnrealCanvasScenePreviewDefs
{
	/** Retry cadence when the budget refused a slot. There is no "a slot freed up" notification, so
	 *  the widget asks again occasionally -- rarely enough to be free, often enough that closing a
	 *  viewer elsewhere fills this tile in with no interaction. */
	static constexpr double NoSlotRetrySeconds = 1.0;

	/** Locked exposure, matching the punch's. Preview content wants a fixed key: auto-exposure
	 *  re-adapts as the camera moves and reads on screen as the model pulsing. */
	static constexpr float FixedEV100 = 0.7f;

	/** Tag on a carried camera. Names the *shape* of the payload, so a future orbit that gains a field
	 *  can bump it and old states will be declined rather than half-read. */
	static const FName OrbitSchema(TEXT("UnrealCanvas.Scene.Orbit.v1"));

	/**
	 * Downward pitch of the default camera. Dead level reads as a flat picture -- no ground plane in
	 * shot, nothing receding -- so a slight tilt is what tells you it is a 3D object without orbiting.
	 * Fifteen degrees keeps it near the web viewer's eleven, so one asset looks the same in both UIs.
	 */
	static constexpr float DefaultViewPitch = -15.f;

	/** Capture acknowledgement: a white wash on success, a longer red one on failure, matching the web
	 *  viewer's timings. Alphas are the peak the fade starts from -- half-strength, since it sits over
	 *  the picture being judged. */
	static constexpr float FlashSuccessSeconds = 0.2f;
	static constexpr float FlashFailureSeconds = 0.6f;
	static constexpr float FlashSuccessAlpha = 0.5f;
	static constexpr float FlashFailureAlpha = 0.35f;

	/** How far the pose has to be off the framing before "you have moved the camera" is true, and hence
	 *  before the host offers a way back. Loose enough that float noise through a save/restore round
	 *  trip does not register, tight enough that one wheel click does. */
	static constexpr float PoseEpsilon = 1e-3f;

	/** The state as the pool reports it. Lowercase and stable: this is what a gate compares against,
	 *  so it is deliberately not the on-screen wording, which is prose and may be reworded. */
	const TCHAR* StateName(EUnrealCanvasScenePreviewState State)
	{
		switch (State)
		{
		case EUnrealCanvasScenePreviewState::Idle:       return TEXT("idle");
		case EUnrealCanvasScenePreviewState::Converting: return TEXT("converting");
		case EUnrealCanvasScenePreviewState::Ready:      return TEXT("ready");
		case EUnrealCanvasScenePreviewState::Failed:     return TEXT("failed");
		case EUnrealCanvasScenePreviewState::Missing:    return TEXT("missing");
		case EUnrealCanvasScenePreviewState::NoHash:     return TEXT("nohash");
		case EUnrealCanvasScenePreviewState::NoSlot:     return TEXT("noslot");
		default:                                   return TEXT("?");
		}
	}
}

/**
 * A camera pose stated RELATIVE to the framing of whatever is on screen, which is what makes it
 * portable between two versions of a result.
 *
 * The absolute pose is the obvious thing to remember and the wrong one. Two versions of a mesh node
 * are regenerations of the same subject, but not at the same scale: a re-run can come back half the
 * size or off-origin, and an absolute camera then lands inside the model or a kilometre away -- so
 * "keep my camera" would be reliable exactly on the runs where it did not matter. Expressed against
 * the new content's own framing, the same numbers mean "the angle I chose, that far out, looking a
 * little left of centre", which survives a change of scale and is what the user actually asked for.
 *
 * `PivotOffset` is in framed-radius units for the same reason `DistanceRatio` is a ratio: both are
 * lengths, and a length in centimetres is a length in the *old* model's world.
 */
struct FUnrealCanvasSceneOrbit
{
	FRotator Rotation = FRotator::ZeroRotator;

	/** Distance to the pivot as a multiple of the framed distance. 1 is exactly framed. */
	float DistanceRatio = 1.f;

	/** Where the camera is looking, relative to the framed centre, in framed-radius units. */
	FVector PivotOffset = FVector::ZeroVector;

	bool IsFramed(const FRotator& FramedRotation) const
	{
		return Rotation.Equals(FramedRotation, UnrealCanvasScenePreviewDefs::PoseEpsilon)
			&& FMath::IsNearlyEqual(DistanceRatio, 1.f, UnrealCanvasScenePreviewDefs::PoseEpsilon)
			&& PivotOffset.IsNearlyZero(UnrealCanvasScenePreviewDefs::PoseEpsilon);
	}
};

/**
 * The orbit on the wire.
 *
 * Flat scalars with spelled-out names rather than a packed array, because this ends up on the debug
 * channel and a gate asserting "the camera survived a version step" reads it there -- `"yaw": -37.5`
 * is an assertion someone can write, `[0,-37.5,0]` is one they get wrong once.
 *
 * `FromJson` requires every field. A partial state is not a state worth adopting: a missing rotation
 * restores the distance and quietly snaps the angle back to front-on, which looks like the feature
 * half-working rather than like a bad payload, and is the harder of the two to diagnose.
 */
namespace UnrealCanvasSceneOrbitJson
{
	TSharedRef<FJsonObject> ToJson(const FUnrealCanvasSceneOrbit& Orbit)
	{
		const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
		Data->SetNumberField(TEXT("pitch"), Orbit.Rotation.Pitch);
		Data->SetNumberField(TEXT("yaw"), Orbit.Rotation.Yaw);
		Data->SetNumberField(TEXT("roll"), Orbit.Rotation.Roll);
		Data->SetNumberField(TEXT("distanceRatio"), Orbit.DistanceRatio);
		Data->SetNumberField(TEXT("pivotX"), Orbit.PivotOffset.X);
		Data->SetNumberField(TEXT("pivotY"), Orbit.PivotOffset.Y);
		Data->SetNumberField(TEXT("pivotZ"), Orbit.PivotOffset.Z);
		return Data;
	}

	bool FromJson(const FJsonObject& Data, FUnrealCanvasSceneOrbit& Out)
	{
		double Pitch = 0.0, Yaw = 0.0, Roll = 0.0, Ratio = 0.0, X = 0.0, Y = 0.0, Z = 0.0;
		if (!Data.TryGetNumberField(TEXT("pitch"), Pitch)
			|| !Data.TryGetNumberField(TEXT("yaw"), Yaw)
			|| !Data.TryGetNumberField(TEXT("roll"), Roll)
			|| !Data.TryGetNumberField(TEXT("distanceRatio"), Ratio)
			|| !Data.TryGetNumberField(TEXT("pivotX"), X)
			|| !Data.TryGetNumberField(TEXT("pivotY"), Y)
			|| !Data.TryGetNumberField(TEXT("pivotZ"), Z))
		{
			return false;
		}

		Out.Rotation = FRotator(Pitch, Yaw, Roll);
		Out.DistanceRatio = float(Ratio);
		Out.PivotOffset = FVector(X, Y, Z);
		return true;
	}
}

/**
 * The viewport client: a router over `IUnrealCanvasSceneContent` handlers and nothing else.
 *
 * It deliberately knows no content classes of its own. Everything it can show comes from the
 * registry, so a module that adds a handler adds a viewable class here with no edit -- and, more
 * usefully, a handler that fails to claim an asset has nothing in this scene to leave behind.
 */
class FUnrealCanvasScenePreviewClient : public FEditorViewportClient
{
public:
	FUnrealCanvasScenePreviewClient(FAdvancedPreviewScene* InPreviewScene, const TWeakPtr<SEditorViewport>& InWidget)
		: FEditorViewportClient(nullptr, InPreviewScene, InWidget)
		, AdvScene(InPreviewScene)
	{
		SetRealtime(true);

		// Fixed rather than adaptive -- see FixedEV100.
		ExposureSettings.bFixed = true;
		ExposureSettings.FixedEV100 = UnrealCanvasScenePreviewDefs::FixedEV100;

		// The HDRI backdrop sphere never shows: content sits in the neutral grey void and keeps the
		// profile's image-based lighting. The floor follows the content's own answer, below.
		if (AdvScene)
		{
			AdvScene->SetEnvironmentVisibility(false, /*bDirect*/ true);
		}

		UnrealCanvasSceneContent::RegisterBuiltInHandlers();
		Handlers = FUnrealCanvasSceneContentRegistry::Get().MakeHandlers(*InPreviewScene);
	}

	/**
	 * First handler whose `CanApply` takes the asset shows it; every other one hides.
	 *
	 * The hide pass is not tidiness. Without it a splat that fails to replace a previously-shown mesh
	 * leaves the mesh on screen under a splat's framing, which reads as "the wrong result is on this
	 * node" -- and since each handler owns its own component, no handler can clear another's.
	 */
	bool ApplyAsset(UObject* Asset)
	{
		IUnrealCanvasSceneContent* Chosen = nullptr;
		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			if (Handle.Content->CanApply(Asset))
			{
				Chosen = &Handle.Content.Get();
				break;
			}
		}

		if (!Chosen)
		{
			UE_LOGF(LogUnrealCanvasViewers, Warning, "[UnrealCanvasViewers] No scene handler for asset class %ls",
				Asset ? *Asset->GetClass()->GetName() : TEXT("null"));
			return false;
		}

		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			if (&Handle.Content.Get() != Chosen)
			{
				Handle.Content->Hide();
			}
		}

		// Before Apply, so the first frame the user sees is already in the right state rather than
		// popping to it: a skeletal mesh with the surface toggled off should not flash opaque.
		Chosen->SetRecentered(bRecentered);
		if (Chosen->SupportsSkeletonControls())
		{
			Chosen->SetShowMesh(bShowMesh);
			Chosen->SetShowSkeleton(bShowSkeleton);
		}

		Chosen->Apply(Asset);
		SetSplatEnvironment(Chosen->WantsSplatEnvironment());
		FrameOn(*Chosen);

		// The one place a carried camera is adopted, and only here: `FrameOn` is also what F, the host's
		// reset and a recentre call, and re-applying the pose from any of those would make the camera
		// impossible to put back. Consumed rather than kept, so a second asset in the same widget starts
		// framed -- the memory belongs to the version step that carried it, not to the widget forever.
		if (PendingOrbit.IsSet())
		{
			ApplyOrbit(PendingOrbit.GetValue());
			PendingOrbit.Reset();
		}
		return true;
	}

	void HideAll()
	{
		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			Handle.Content->Hide();
		}
	}

	/** Reframe on whatever is showing -- what F and the host's reset call. */
	void FocusOnContent()
	{
		if (const IUnrealCanvasSceneContent* Showing = ShowingHandler())
		{
			FrameOn(*Showing);
		}
	}

	/** True once something has been framed, i.e. once the pose accessors below have a reference to
	 *  answer against. False on an empty scene, where every pose question is meaningless. */
	bool HasFraming() const { return bHasFraming; }

	/** The current camera, relative to the framing. See FUnrealCanvasSceneOrbit for why relative. */
	FUnrealCanvasSceneOrbit GetOrbit() const
	{
		FUnrealCanvasSceneOrbit Orbit;
		if (!bHasFraming)
		{
			return Orbit;
		}

		const FVector Pivot = GetLookAtLocation();
		Orbit.Rotation = GetViewRotation();
		Orbit.DistanceRatio = FramedDistance > 0.f
			? float(FVector::Dist(GetViewLocation(), Pivot)) / FramedDistance
			: 1.f;
		Orbit.PivotOffset = FramedRadius > 0.f ? (Pivot - FramedOrigin) / FramedRadius : FVector::ZeroVector;
		return Orbit;
	}

	void ApplyOrbit(const FUnrealCanvasSceneOrbit& Orbit)
	{
		if (!bHasFraming)
		{
			return;
		}

		const FVector Pivot = FramedOrigin + Orbit.PivotOffset * FramedRadius;

		// Floored for the same reason FrameOn floors its distance: a ratio applied to a degenerate
		// framing can put the camera on the pivot, and a camera at zero distance has no orbit to return
		// from -- the drag that would pull it back out is computed from the distance it no longer has.
		const float Distance = FMath::Max(1.f, FramedDistance * Orbit.DistanceRatio);

		SetLookAtLocation(Pivot);
		SetViewRotation(Orbit.Rotation);
		SetViewLocation(Pivot - Orbit.Rotation.Vector() * Distance);
		Invalidate();
	}

	/** Adopted by the next `ApplyAsset`, not now: a restore arrives while the import is still running,
	 *  which is the whole reason this is a stash rather than a call. */
	void SetPendingOrbit(const FUnrealCanvasSceneOrbit& Orbit) { PendingOrbit = Orbit; }

	/** Whether the camera is still where framing put it. What the host reads to decide whether there is
	 *  anything to offer a way back from. */
	bool IsAtFramedPose() const
	{
		return !bHasFraming || GetOrbit().IsFramed(FramedRotation);
	}

	IUnrealCanvasSceneContent* ShowingHandler() const
	{
		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			if (Handle.Content->IsShowing())
			{
				return &Handle.Content.Get();
			}
		}
		return nullptr;
	}

	/** The registered name of whatever is showing, or NAME_None. The one externally-visible fact that
	 *  separates a skeletal import from a static one -- see FUnrealCanvasLiveMediaReport::Content. */
	FName ShowingContentName() const
	{
		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			if (Handle.Content->IsShowing())
			{
				return Handle.Name;
			}
		}
		return NAME_None;
	}

	void SetRecentered(bool bIn)
	{
		bRecentered = bIn;
		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			Handle.Content->SetRecentered(bIn);
		}
		Invalidate();
	}

	void SetShowMesh(bool bShow)
	{
		bShowMesh = bShow;
		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			if (Handle.Content->SupportsSkeletonControls())
			{
				Handle.Content->SetShowMesh(bShow);
			}
		}
		Invalidate();
	}

	void SetShowSkeleton(bool bShow)
	{
		bShowSkeleton = bShow;
		for (const FUnrealCanvasSceneContentHandle& Handle : Handlers)
		{
			if (Handle.Content->SupportsSkeletonControls())
			{
				Handle.Content->SetShowSkeleton(bShow);
			}
		}
		Invalidate();
	}

	/**
	 * Tick the preview world, which nothing else does.
	 *
	 * `FEditorViewportClient::Tick` does not, and neither does `FAdvancedPreviewScene::Tick` (that one
	 * turns the lighting rig and refreshes the sky capture, not the level) -- every asset editor in the
	 * engine ticks its own preview world from here, and this client had not. `UDebugSkelMeshComponent`
	 * evaluates its bone transforms on tick, so `GetNumDrawTransform()` stayed at zero and the bone
	 * overlay returned before drawing a thing; skeletal *animation* never advanced either, which is the
	 * more expensive half and would have read as "our importer drops animation".
	 *
	 * Deliberately NOT the reason the Surface toggle looked dead, though it was blamed for it at the
	 * time and the wrong explanation is worth naming: `USceneComponent::SetVisibility` only marks the
	 * render state dirty, so it does look like something a missing world tick would strand -- but
	 * `UEditorEngine::Tick` walks every `UWorld` with pending updates and calls
	 * `SendAllEndOfFrameUpdates()` on each, every editor tick, world tick or not. Visibility was being
	 * flushed the whole time. What actually froze the picture was outside this plugin entirely
	 * (`-RenderOffScreen` throttles the editor to 3fps, below `SEditorViewport`'s own 0.25s visibility
	 * threshold -- see `scripts/slate-drive/editor.ps1`), and the cost of the wrong answer was a rebuild
	 * cycle spent here.
	 */
	virtual void Tick(float DeltaSeconds) override
	{
		FEditorViewportClient::Tick(DeltaSeconds);
		if (AdvScene)
		{
			if (UWorld* World = AdvScene->GetWorld())
			{
				World->Tick(LEVELTICK_All, DeltaSeconds);
			}
		}
	}

	/**
	 * Keep rendering when there is no window on screen -- but only for a headless-driven editor.
	 *
	 * `UEditorEngine::UpdateSingleViewportClient` is never reached for a client whose windows are all
	 * hidden unless it asks (`EditorEngine.cpp`: `!bAllWindowsHidden || WantsDrawWhenAppIsHidden()`),
	 * and `-RenderOffScreen` -- the flag that makes this editor drivable on a machine someone is using
	 * -- hides every window by construction. The result is a scene that renders once and then freezes
	 * while Slate keeps repainting the UI around a stale render target: buttons highlight, toggles
	 * report their new state, and the picture never moves. Nothing about it reproduces for a user,
	 * which is exactly what makes it expensive -- a screenshot gate on any 3D viewer would measure the
	 * first frame forever and call every subsequent change a no-op.
	 *
	 * Gated on the flag rather than answered `true` outright, because the engine's default is the right
	 * one for a real editor: a minimised Unreal Canvas should not go on rendering preview scenes nobody can
	 * see. Read once -- the command line does not change, and this is asked per viewport per frame.
	 */
	virtual bool WantsDrawWhenAppIsHidden() const override
	{
		static const bool bDrivenOffScreen = FParse::Param(FCommandLine::Get(), TEXT("RenderOffScreen"));
		return bDrivenOffScreen;
	}

	/**
	 * Hand the frame to whatever is showing, and draw nothing here.
	 *
	 * The client is a router with no content knowledge -- that is the whole shape of this file -- and a
	 * client that drew a bone overlay itself would have to know which content class has bones. Routing
	 * the call also closes a lifetime window: the thing that owns the component is the thing reading
	 * its transforms, so a handler that has stood down cannot still be drawn from.
	 */
	virtual void Draw(const FSceneView* View, FPrimitiveDrawInterface* PDI) override
	{
		FEditorViewportClient::Draw(View, PDI);
		if (const IUnrealCanvasSceneContent* Showing = ShowingHandler())
		{
			Showing->Draw(PDI);
		}
	}

	/**
	 * Fly speed scales with distance to the subject, on by default.
	 *
	 * A preview scene has no fixed scale -- a 3cm ring and a 40m building are framed identically -- so one
	 * constant speed cannot serve both. The engine's switch is a single global shared with the level
	 * viewport, so this stays per-viewport rather than changing how the user flies around their level.
	 *
	 * A change to that global is still adopted, so the stock toolbar checkbox works once touched. Only the
	 * opening frame can disagree with it; Unreal Canvas's own control row always tells the truth.
	 */
	virtual bool ShouldScaleCameraSpeedByDistance() const override
	{
		const bool bGlobal = FEditorViewportClient::ShouldScaleCameraSpeedByDistance();
		if (bGlobal != bLastSeenGlobalSpeedScaling)
		{
			bLastSeenGlobalSpeedScaling = bGlobal;
			bDistanceScaledSpeed = bGlobal;
		}
		return bDistanceScaledSpeed;
	}

	void SetDistanceScaledSpeed(bool bIn) { bDistanceScaledSpeed = bIn; }

	/** Reads through the same adoption path as the engine's own call, so the control row cannot report
	 *  one thing while the camera does another. */
	bool IsDistanceScaledSpeed() const { return ShouldScaleCameraSpeedByDistance(); }

	/**
	 * F reframes, always.
	 *
	 * The flight camera binds F to "move down in local space" and swallows every key while a mouse
	 * button is held, so without this intercept F could never reach a focus command mid-navigation --
	 * it would just descend. Local-down stays on Q, and getting back to the model you flew away from
	 * is worth more than a duplicate down key.
	 */
	virtual bool InputKey(const FInputKeyEventArgs& EventArgs) override
	{
		if (EventArgs.Key == EKeys::F && EventArgs.Event == IE_Pressed)
		{
			FocusOnContent();
			return true;
		}
		return FEditorViewportClient::InputKey(EventArgs);
	}

private:
	void FrameOn(const IUnrealCanvasSceneContent& Content)
	{
		const FBoxSphereBounds Bounds = Content.GetVisibleBounds();

		// Floored, because a degenerate import reports a zero radius and the camera would land
		// inside the model with the near plane clipping everything.
		const float Distance =
			FMath::Max(100.0f, float(Bounds.SphereRadius) * Content.GetFramingDistanceMultiplier());

		/**
		 * A fixed pose, set before placement, so "framed" is one view rather than wherever the camera
		 * happened to point. That gives the tilt (see DefaultViewPitch) and makes reset honest:
		 * `FramedRotation` is what the way-back affordance measures against, so recording whatever
		 * rotation was current meant pressing it redefined where back was instead of going there.
		 *
		 * Yaw stays at zero -- choosing an azimuth would change which side of every existing result
		 * opens facing the user.
		 */
		SetViewRotation(FRotator(UnrealCanvasScenePreviewDefs::DefaultViewPitch, 0.f, 0.f));

		SetLookAtLocation(Bounds.Origin);
		SetViewLocationForOrbiting(Bounds.Origin, Distance);

		// Recorded here rather than recomputed on demand, because it is the *framing that happened* that
		// a carried pose is relative to -- asking the content again later would answer for whatever it
		// has become since (a skeleton toggled off changes the visible bounds), and the pose would drift
		// under a camera nobody touched. `FramedRadius` floored separately from the distance: the
		// distance carries a per-content multiplier and this must stay a pure length.
		FramedOrigin = Bounds.Origin;
		FramedDistance = Distance;
		FramedRadius = FMath::Max(1.f, float(Bounds.SphereRadius));
		FramedRotation = GetViewRotation();
		bHasFraming = true;

		Invalidate();
	}

	/** Floor off for self-lit content: a splat carries its own lighting, and the floor plane slices
	 *  any subject reconstructed at or below the origin. */
	void SetSplatEnvironment(bool bSplat)
	{
		if (bSplatEnvironment == bSplat || !AdvScene)
		{
			return;
		}
		bSplatEnvironment = bSplat;
		AdvScene->SetFloorVisibility(!bSplat, /*bDirect*/ true);
	}

	FAdvancedPreviewScene* AdvScene = nullptr; // owned by the widget, which outlives this client
	TArray<FUnrealCanvasSceneContentHandle> Handlers;

	/** The framing the last `FrameOn` produced -- the frame of reference every pose here is stated in. */
	FVector FramedOrigin = FVector::ZeroVector;
	FRotator FramedRotation = FRotator::ZeroRotator;
	float FramedDistance = 0.f;
	float FramedRadius = 0.f;
	bool bHasFraming = false;

	TOptional<FUnrealCanvasSceneOrbit> PendingOrbit;

	bool bSplatEnvironment = false;
	bool bRecentered = false;
	bool bShowMesh = true;
	bool bShowSkeleton = false;

	/** Mutable because the adoption happens inside the const `ShouldScaleCameraSpeedByDistance` the
	 *  engine calls -- there is no other moment to notice the global moved, since nothing broadcasts it. */
	mutable bool bDistanceScaledSpeed = true;
	mutable bool bLastSeenGlobalSpeedScaling =
		GetDefault<ULevelEditorViewportSettings>()->bUseDistanceScaledCameraSpeed;
};

/**
 * The viewport widget: owns the preview scene and the client, and nothing else.
 *
 * Also the host of the *engine's* viewport toolbar -- the view-mode and show-flags row a user of any
 * other UE viewport already knows. That is a deliberate non-port: the web UI composites a picture of
 * this toolbar over a hole-punched viewport and re-implements nothing, so "wireframe" and "unlit"
 * there are UE's own, and re-creating them as Unreal Canvas toggles would be a second implementation of
 * something the host already ships -- and a strictly worse one, since it would carry three of the
 * forty show flags a real viewport offers. Implementing ICommonEditorViewportToolbarInfoProvider is
 * the whole cost, and `SEditorViewport` handles the legacy/new toolbar swap from there.
 *
 * Gated on `bShowToolbar` rather than always on: in a node tile the viewport is HitTestInvisible and
 * ~200px tall, so a toolbar would be both unusable and most of the picture.
 */
class SUnrealCanvasSceneViewport
	: public SEditorViewport
	, public ICommonEditorViewportToolbarInfoProvider
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasSceneViewport)
		: _ShowToolbar(false)
	{}
		SLATE_ARGUMENT(bool, ShowToolbar)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		bShowToolbar = InArgs._ShowToolbar;
		// The same UAssetViewerSettings profile the static-mesh editor uses (environment, key light,
		// floor), so a Unreal Canvas preview and an asset-editor preview of the same mesh are comparable --
		// which is the whole claim "we can view this natively" is making.
		PreviewScene = MakeShared<FAdvancedPreviewScene>(FPreviewScene::ConstructionValues());
		SEditorViewport::Construct(SEditorViewport::FArguments());
	}

	//~ ICommonEditorViewportToolbarInfoProvider
	virtual TSharedRef<SEditorViewport> GetViewportWidget() override { return SharedThis(this); }
	virtual TSharedPtr<FExtender> GetExtenders() const override { return MakeShared<FExtender>(); }
	virtual void OnFloatingButtonClicked() override {}
	//~ End ICommonEditorViewportToolbarInfoProvider

	virtual ~SUnrealCanvasSceneViewport() override
	{
		// The client caches a raw FPreviewScene*; drop it before the scene does.
		Client.Reset();
	}

	TSharedPtr<FUnrealCanvasScenePreviewClient> GetUnrealCanvasClient() const { return Client; }

	/** The scene itself, for the lighting controls. Null only before Construct. */
	TSharedPtr<FAdvancedPreviewScene> GetPreviewScene() const { return PreviewScene; }

	//~ SEditorViewport
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
	{
		Client = MakeShared<FUnrealCanvasScenePreviewClient>(PreviewScene.Get(), SharedThis(this));
		return Client.ToSharedRef();
	}

	virtual void OnFocusViewportToSelection() override
	{
		if (Client.IsValid())
		{
			Client->FocusOnContent();
		}
	}

	/**
	 * The engine's own toolbar, or none.
	 *
	 * `BuildViewportToolbar` and not `MakeViewportToolbar`: the legacy hook is `final` as of 5.7 and
	 * cannot be overridden at all. Returning SCommonEditorViewportToolbarBase from the new hook still
	 * gets both styles -- `SEditorViewport::Construct` recognises this exact shape and registers it as
	 * auto-upgradable in either direction, so which row the user sees follows the editor's own
	 * old-vs-new toolbar setting rather than a choice made here.
	 */
	virtual TSharedPtr<SWidget> BuildViewportToolbar() override
	{
		if (!bShowToolbar)
		{
			return nullptr;
		}
		return SNew(SCommonEditorViewportToolbarBase, SharedThis(this))
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ScenePreview.ViewportToolbar")));
	}

private:
	TSharedPtr<FAdvancedPreviewScene> PreviewScene;
	TSharedPtr<FUnrealCanvasScenePreviewClient> Client;
	bool bShowToolbar = false;
};

void SUnrealCanvasScenePreview::Construct(const FArguments& InArgs)
{
	FilePath = InArgs._FilePath;
	ContentHash = InArgs._ContentHash;
	NodeId = InArgs._NodeId;
	CacheEntry = InArgs._CacheEntry;
	MaxDim = InArgs._MaxDim;
	BasePriority = InArgs._BasePriority;
	PriorityBonus = InArgs._PriorityBonus;
	bAllowNavigation = InArgs._AllowNavigation;
	StandInFactory = InArgs._StandInFactory;

	if (const FUnrealCanvasConversionKindDesc* Desc =
		UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(FPaths::GetExtension(FilePath)))
	{
		Kind = Desc->Kind;
		Recipe = Desc->Recipe;
	}

	ChildSlot
	[
		SNew(SOverlay)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ScenePreview")))

		+ SOverlay::Slot()
		[
			SAssignNew(ViewportHost, SBox)
			// Off in a tile: inside the graph a drag moves the node and the wheel is the canvas zoom,
			// and a viewport that captured either would break the canvas it is sitting in. HitTestInvisible
			// rather than a disabled state, so it still renders -- the picture is the point.
			.Visibility(bAllowNavigation ? EVisibility::Visible : EVisibility::HitTestInvisible)
		]

		// The stand-in still, drawn while the pool has refused this viewer a slot -- which on a crowded
		// canvas is a permanent condition for some tiles, not a transient one. Above the viewport host,
		// which holds nothing in that state, and below the status line so a state with something left to
		// say can still say it.
		+ SOverlay::Slot()
		[
			SAssignNew(StandInHost, SBox)
			.Visibility(this, &SUnrealCanvasScenePreview::GetStandInVisibility)
		]

		// The honest half of the widget. An empty tile is indistinguishable from a broken one, and
		// four of these states -- converting, no slot, no hash, missing -- are things someone would
		// otherwise file as "meshes do not work in the native UI".
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ScenePreview.Status")))
			.Visibility(this, &SUnrealCanvasScenePreview::GetStatusVisibility)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			.ColorAndOpacity(FSlateColor(FLinearColor(0.6f, 0.6f, 0.6f)))
			.Justification(ETextJustify::Center)
			.AutoWrapText(true)
			.Text(this, &SUnrealCanvasScenePreview::GetStatusText)
		]

		// The capture acknowledgement, over everything -- including the status line, since a capture can
		// only happen while a picture is up and the wash is meant to read as the picture being taken.
		+ SOverlay::Slot()
		[
			SNew(SImage)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ScenePreview.CaptureFlash")))
			.Visibility(this, &SUnrealCanvasScenePreview::GetFlashVisibility)
			.Image(FAppStyle::GetBrush("WhiteBrush"))
			.ColorAndOpacity(this, &SUnrealCanvasScenePreview::GetFlashColor)
		]
	];

	// Subscribed once, for the widget's whole life, rather than around each pending conversion: the
	// callback filters on the key it is waiting for anyway, and a subscription that only exists during
	// the window it is needed is a subscription that can be missed -- the cache broadcasts on the game
	// thread and a conversion queued by another viewer can land before this one gets to subscribe.
	if (GEditor)
	{
		if (UUnrealCanvasAssetConversionCache* Cache = GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>())
		{
			EntryReadyHandle = Cache->OnEntryReady.AddRaw(this, &SUnrealCanvasScenePreview::HandleCacheEntryReady);
		}
	}

	// Immediately rather than on first paint: a canvas of mesh tiles should fill in as it opens, and
	// the budget is what keeps that from being one viewport per result.
	EnsureResolved();
}

SUnrealCanvasScenePreview::~SUnrealCanvasScenePreview()
{
	if (EntryReadyHandle.IsValid() && GEditor)
	{
		if (UUnrealCanvasAssetConversionCache* Cache = GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>())
		{
			Cache->OnEntryReady.Remove(EntryReadyHandle);
		}
	}

	// Raw `this`, not SharedThis: the shared reference is already gone by the time a destructor runs.
	FUnrealCanvasLiveMediaBudget::Get().Release(this);
}

void SUnrealCanvasScenePreview::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	if (State == EUnrealCanvasScenePreviewState::NoSlot && InCurrentTime >= NextSlotRetryTime)
	{
		State = EUnrealCanvasScenePreviewState::Idle;
		EnsureResolved();
	}
}

void SUnrealCanvasScenePreview::EnsureResolved()
{
	// Terminal or already-waiting states are not retried from here. `Converting` ends on the cache's
	// callback, and re-entering it would queue the same conversion again every tick.
	if (State != EUnrealCanvasScenePreviewState::Idle)
	{
		return;
	}

	if (Kind.IsEmpty())
	{
		// The factory only builds this widget for a registered extension, so reaching here means the
		// registry changed underneath us. Say so rather than showing an empty viewport.
		UE_LOGF(LogUnrealCanvasViewers, Warning, "[UnrealCanvasViewers] No conversion kind for '%ls'", *FilePath);
		State = EUnrealCanvasScenePreviewState::Failed;
		return;
	}

	if (!FPaths::FileExists(FilePath))
	{
		UE_LOGF(LogUnrealCanvasViewers, Warning, "[UnrealCanvasViewers] No file at '%ls'", *FilePath);
		State = EUnrealCanvasScenePreviewState::Missing;
		return;
	}

	UUnrealCanvasAssetConversionCache* Cache =
		GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
	if (!Cache)
	{
		State = EUnrealCanvasScenePreviewState::Failed;
		return;
	}

	const FUnrealCanvasConversionKindDesc* Desc = UUnrealCanvasAssetConversionCache::FindConversionKind(Kind);
	const bool bHasHash = UUnrealCanvasAssetConversionCache::IsValidArtifactHash(ContentHash);
	if (!bHasHash && (!Desc || !Desc->TransientImport))
	{
		// Not a failure and not worth a log line: the cache is addressed by hash, so a result with no
		// hash has no entry and never will. Converting under a guessed key would mount another
		// artifact's entry and look entirely convincing, which is strictly worse than saying so.
		State = EUnrealCanvasScenePreviewState::NoHash;
		return;
	}

	// The slot is claimed before anything expensive happens -- the import, the scene, the viewport --
	// rather than after, so a refused tile costs a string compare.
	const TSharedRef<IUnrealCanvasLiveMediaClient> Self = StaticCastSharedRef<IUnrealCanvasLiveMediaClient>(SharedThis(this));
	if (!FUnrealCanvasLiveMediaBudget::Get().Request(Self))
	{
		State = EUnrealCanvasScenePreviewState::NoSlot;
		NextSlotRetryTime = FPlatformTime::Seconds() + UnrealCanvasScenePreviewDefs::NoSlotRetrySeconds;
		EnsureStandIn();
		return;
	}

	if (!bHasHash)
	{
		// Hash-less but the kind can preview one anyway (a pre-run upload). Transient: no mount, no
		// cache entry, nothing to own.
		FString Error;
		UObject* Transient = Desc->TransientImport(FilePath, Error);
		if (Transient)
		{
			EnsureViewport();
			if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient()->ApplyAsset(Transient))
			{
				ShownAssetPath = Transient->GetPathName();
				State = EUnrealCanvasScenePreviewState::Ready;
				return;
			}
		}
		UE_LOGF(LogUnrealCanvasViewers, Warning, "[UnrealCanvasViewers] Transient %ls import failed for '%ls': %ls",
			*Kind, *FilePath, *Error);
		Teardown(EUnrealCanvasScenePreviewState::Failed);
		return;
	}

	FSoftObjectPath Primary;
	const UUnrealCanvasAssetConversionCache::EResolve Resolve = Cache->ResolveOrEnqueue(Kind, FilePath, ContentHash, Primary);

	switch (Resolve)
	{
	case UUnrealCanvasAssetConversionCache::EResolve::Hit:
		if (ShowAssetAt(Primary))
		{
			State = EUnrealCanvasScenePreviewState::Ready;
		}
		else if (Cache->IsMountSettling())
		{
			// The load raced a just-registered mount; the async loader notices new mount points late on
			// some engine versions. The entry is fine -- retry next tick without burning the one heal.
			State = EUnrealCanvasScenePreviewState::Idle;
		}
		else if (!bHealed)
		{
			// Almost certainly an entry written by a NEWER engine, the one direction UE cannot read.
			// Drop it so the next resolve regenerates at this version, which everyone at-or-above loads.
			bHealed = true;
			Cache->NotifyLoadFailed(ContentHash, Recipe);
			State = EUnrealCanvasScenePreviewState::Idle;
		}
		else
		{
			Teardown(EUnrealCanvasScenePreviewState::Failed);
		}
		break;

	case UUnrealCanvasAssetConversionCache::EResolve::Pending:
		PendingKey = UUnrealCanvasAssetConversionCache::MakeKey(ContentHash, Recipe);
		State = EUnrealCanvasScenePreviewState::Converting;
		UE_LOGF(LogUnrealCanvasViewers, Log, "[UnrealCanvasViewers] converting %ls (%ls)", *PendingKey, *Kind);
		break;

	default:
		// Rejected: nothing was queued and OnEntryReady will never fire for this request, so waiting
		// would hang the tile on "converting" forever.
		Teardown(EUnrealCanvasScenePreviewState::Failed);
		break;
	}
}

void SUnrealCanvasScenePreview::EnsureViewport()
{
	if (Viewport.IsValid() || !ViewportHost.IsValid())
	{
		return;
	}

	// Same gate as the host box's hit-testing: a viewport a user cannot navigate is a picture, and a
	// picture does not need a view-mode menu -- in a ~200px node tile the toolbar would also be most of
	// the tile. Where navigation IS allowed (maximize, details) it is a real viewport and gets the row a
	// user of any other UE viewport already knows.
	SAssignNew(Viewport, SUnrealCanvasSceneViewport).ShowToolbar(bAllowNavigation);

	// Seed from the scene on first build, then push back whatever the user has since chosen. The scene is
	// created lazily and destroyed outright when the pool revokes the slot, so without the second half a
	// viewer that came back would silently return to the profile's key light while its controls went on
	// reporting the chosen values.
	SeedLightingFromScene();
	SetLightIntensity(LightIntensity);
	ApplyLightDirection();

	// Same reason as the lighting above: the client is rebuilt with its own defaults every time the pool
	// gives this viewer a slot back, so a choice the user made before a revocation has to be re-pushed or
	// it quietly reverts while the control goes on reporting it.
	SetDistanceScaledCameraSpeed(bDistanceScaledCameraSpeed);

	ViewportHost->SetContent(Viewport.ToSharedRef());

	// The single funnel every `ApplyAsset` passes through, which is why a carried camera is handed over
	// here rather than at each call site. A restore lands while the import is still running -- there is
	// no client to tell until this runs -- so the widget holds the state and the client gets it the
	// moment one exists.
	FUnrealCanvasSceneOrbit Orbit;
	if (PendingNavigation.IsValid() && UnrealCanvasSceneOrbitJson::FromJson(*PendingNavigation.Data, Orbit))
	{
		Viewport->GetUnrealCanvasClient()->SetPendingOrbit(Orbit);
	}
	PendingNavigation = {};
}

bool SUnrealCanvasScenePreview::ShowAssetAt(const FSoftObjectPath& Primary)
{
	UObject* Asset = Primary.TryLoad();
	if (!Asset)
	{
		return false;
	}

	EnsureViewport();
	if (!Viewport.IsValid() || !Viewport->GetUnrealCanvasClient()->ApplyAsset(Asset))
	{
		return false;
	}

	ShownAssetPath = Primary.ToString();
	UE_LOGF(LogUnrealCanvasViewers, Log, "[UnrealCanvasViewers] %ls: showing %ls (%ls)",
		*Kind, *ShownAssetPath, *Asset->GetClass()->GetName());
	return true;
}

void SUnrealCanvasScenePreview::HandleCacheEntryReady(const FString& Key, bool bSuccess, const FSoftObjectPath& Primary)
{
	if (Key != PendingKey)
	{
		return;
	}
	PendingKey.Reset();

	if (bSuccess && ShowAssetAt(Primary))
	{
		State = EUnrealCanvasScenePreviewState::Ready;
		return;
	}

	// Every request has to terminate in ready or failed. A conversion that reported success but cannot
	// be displayed -- a class with no registered handler, a package that will not load -- is still an
	// end state, and leaving it on "converting" would be a tile that spins for the rest of the session.
	UE_LOGF(LogUnrealCanvasViewers, Warning, "[UnrealCanvasViewers] %ls converted but cannot be shown (%ls)",
		*Key, bSuccess ? TEXT("no handler, or the package failed to load") : TEXT("conversion failed"));
	Teardown(EUnrealCanvasScenePreviewState::Failed);
}

void SUnrealCanvasScenePreview::Teardown(EUnrealCanvasScenePreviewState NewState)
{
	if (Viewport.IsValid())
	{
		if (const TSharedPtr<FUnrealCanvasScenePreviewClient> Client = Viewport->GetUnrealCanvasClient())
		{
			Client->HideAll();
		}
		if (ViewportHost.IsValid())
		{
			ViewportHost->SetContent(SNullWidget::NullWidget);
		}
		// Dropped rather than hidden: the scene, its render target and its client all die with the
		// widget, and a hidden preview scene still costs a preview scene.
		Viewport.Reset();
	}

	PendingKey.Reset();
	ShownAssetPath.Reset();
	State = NewState;

	FUnrealCanvasLiveMediaBudget::Get().Release(this);
}

int32 SUnrealCanvasScenePreview::GetLiveMediaPriority() const
{
	// No hover bonus here, unlike the video preview: a node tile does not take the mouse
	// (AllowNavigation is off inside the graph), so IsHovered would be answering about the widget the
	// pointer happens to be over rather than about anything the user asked for.
	return BasePriority + PriorityBonus.Get(0);
}

void SUnrealCanvasScenePreview::OnLiveMediaRevoked()
{
	Teardown(EUnrealCanvasScenePreviewState::NoSlot);
	NextSlotRetryTime = FPlatformTime::Seconds() + UnrealCanvasScenePreviewDefs::NoSlotRetrySeconds;
	EnsureStandIn();
}

FUnrealCanvasLiveMediaReport SUnrealCanvasScenePreview::ReportLiveMedia() const
{
	FUnrealCanvasLiveMediaReport Report;
	// The conversion kind, which is exactly the pool's vocabulary ("mesh", "splat") -- not the node
	// kind, which the pool never sees.
	Report.Kind = Kind.IsEmpty() ? TEXT("scene") : Kind;
	Report.Source = FPaths::GetCleanFilename(FilePath);
	Report.Node = NodeId;
	Report.State = UnrealCanvasScenePreviewDefs::StateName(State);

	// Which handler took it, and what it mounted. `Kind` cannot answer the first: it comes from the
	// file extension, and both a rigged and an unrigged glTF are `mesh`. Asked of the client rather
	// than remembered here, so a handler that stood down cannot leave a stale claim behind.
	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid())
	{
		const FName ContentName = Viewport->GetUnrealCanvasClient()->ShowingContentName();
		if (!ContentName.IsNone())
		{
			Report.Content = ContentName.ToString();
			Report.Asset = ShownAssetPath;
		}
	}

	// A scene has no timeline, so playback and progress stay at their defaults rather than being
	// invented; `Kind` and `State` are what a reader of this report keys on.
	return Report;
}

bool SUnrealCanvasScenePreview::IsShowingContent() const
{
	return Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid()
		&& Viewport->GetUnrealCanvasClient()->ShowingHandler() != nullptr;
}

void SUnrealCanvasScenePreview::FrameContent()
{
	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid())
	{
		Viewport->GetUnrealCanvasClient()->FocusOnContent();
	}
}

/**
 * Zoom as a percentage of the framed distance, which is what makes one header readout honest over two
 * unrelated viewers: the image preview reports zoom relative to fit, and "closer than framing" is the
 * same statement about a mesh. Inverted from the ratio because distance and magnification run opposite
 * ways -- half the framed distance is 200%, not 50%.
 *
 * A readout and nothing more: the way-back button asks `HasNavigationState` instead, so this is free
 * to say where the camera is at the framed pose rather than going quiet in order to hide a button.
 * It reports "Fit" there, the same word the image viewer uses, because it means the same thing --
 * framed to the content -- and the header should read the same for whatever is below it.
 *
 * Empty still means one thing: there is no content, so there is nothing to be positioned relative to.
 */
FText SUnrealCanvasScenePreview::GetNavigationStatus() const
{
	if (!Viewport.IsValid() || !Viewport->GetUnrealCanvasClient().IsValid())
	{
		return FText::GetEmpty();
	}

	const TSharedPtr<FUnrealCanvasScenePreviewClient> Client = Viewport->GetUnrealCanvasClient();
	if (!Client->HasFraming())
	{
		return FText::GetEmpty();
	}

	if (Client->IsAtFramedPose())
	{
		return LOCTEXT("SceneFramed", "Fit");
	}

	const float Ratio = Client->GetOrbit().DistanceRatio;
	const int32 Percent = Ratio > KINDA_SMALL_NUMBER ? FMath::RoundToInt(100.f / Ratio) : 0;
	return FText::AsPercent(Percent / 100.f);
}

void SUnrealCanvasScenePreview::ResetNavigation()
{
	FrameContent();
}

/**
 * Whether the camera has been moved off the pose framing put it in.
 *
 * The scene's half of the same single statement the image viewer makes about fit -- the header asks
 * it to decide whether to offer a way back, and `SaveNavigation` asks it to decide whether there is a
 * camera worth carrying. Two reasons the framed pose is deliberately "nothing" rather than a pose
 * expressed as 1.0: the next body frames on its own content anyway, so restoring it would be a slower
 * route to where it was already going; and an empty save from a viewer that *was* holding the carried
 * state is how the host learns a reset happened, so reporting the default here would make "Reset
 * view, then Right" bring the discarded camera straight back.
 */
bool SUnrealCanvasScenePreview::HasNavigationState() const
{
	if (!Viewport.IsValid() || !Viewport->GetUnrealCanvasClient().IsValid())
	{
		return false;
	}

	const TSharedPtr<FUnrealCanvasScenePreviewClient> Client = Viewport->GetUnrealCanvasClient();

	// Nothing has been framed, so there is no frame of reference to state a pose against -- and a pose
	// stated against the identity framing would restore as "1x the distance of nothing".
	return Client->HasFraming() && !Client->IsAtFramedPose();
}

FUnrealCanvasNavigationState SUnrealCanvasScenePreview::SaveNavigation() const
{
	if (!HasNavigationState())
	{
		return {};
	}

	const TSharedPtr<FUnrealCanvasScenePreviewClient> Client = Viewport->GetUnrealCanvasClient();

	FUnrealCanvasNavigationState Out;
	Out.Schema = UnrealCanvasScenePreviewDefs::OrbitSchema;
	Out.Data = UnrealCanvasSceneOrbitJson::ToJson(Client->GetOrbit());
	return Out;
}

/**
 * Takes a pose from a viewer being thrown away, and does NOT necessarily apply it now.
 *
 * A restore lands the instant the host builds this widget, which is before the conversion cache has
 * been asked and long before an import has produced anything to look at -- so applying only to a live
 * viewport would silently drop every restore on the code path that matters. Stash it, and hand it over
 * in `EnsureViewport` for the client to consume after the next `FrameOn`.
 *
 * The schema check is the receiver's job because only the receiver knows what it can read: the host
 * carries one state and offers it to whatever it just built, so an image viewer's zoom arriving here
 * is routine rather than a bug -- and reading its fields as an orbit would fling the camera somewhere
 * with total confidence.
 */
bool SUnrealCanvasScenePreview::RestoreNavigation(const FUnrealCanvasNavigationState& InState)
{
	FUnrealCanvasSceneOrbit Orbit;
	if (InState.Schema != UnrealCanvasScenePreviewDefs::OrbitSchema
		|| !InState.Data.IsValid()
		|| !UnrealCanvasSceneOrbitJson::FromJson(*InState.Data, Orbit))
	{
		return false;
	}

	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid() && IsShowingContent())
	{
		Viewport->GetUnrealCanvasClient()->ApplyOrbit(Orbit);
	}
	else
	{
		PendingNavigation = InState;
	}
	return true;
}

void SUnrealCanvasScenePreview::SetDistanceScaledCameraSpeed(bool bIn)
{
	bDistanceScaledCameraSpeed = bIn;
	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid())
	{
		Viewport->GetUnrealCanvasClient()->SetDistanceScaledSpeed(bIn);
	}
}

bool SUnrealCanvasScenePreview::IsDistanceScaledCameraSpeed() const
{
	/**
	 * Asked of the client when there is one, and cached back. The client notices the engine's global
	 * checkbox move, so it is authoritative -- but it does not survive losing a live-media slot, and
	 * `EnsureViewport` re-pushes this copy. Without the write-back, a viewer evicted and restored would
	 * silently undo the user's last choice.
	 */
	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid())
	{
		bDistanceScaledCameraSpeed = Viewport->GetUnrealCanvasClient()->IsDistanceScaledSpeed();
	}
	return bDistanceScaledCameraSpeed;
}

void SUnrealCanvasScenePreview::SeedLightingFromScene()
{
	if (bLightingSeeded || !Viewport.IsValid())
	{
		return;
	}

	const TSharedPtr<FAdvancedPreviewScene> Scene = Viewport->GetPreviewScene();
	if (!Scene.IsValid())
	{
		return;
	}

	// From the scene's OWN key light, not from constants: the profile decides what a preview is lit
	// like, and defaults invented here would make "differs from default" true the moment the widget
	// opened -- putting a reset affordance on every slider of an untouched viewer.
	if (const UDirectionalLightComponent* Light = Scene->DirectionalLight)
	{
		LightIntensity = Light->Intensity;
		const FRotator Rotation = Light->GetComponentRotation();
		LightYaw = Rotation.Yaw;
		LightPitch = Rotation.Pitch;
	}

	DefaultLightIntensity = LightIntensity;
	DefaultLightYaw = LightYaw;
	DefaultLightPitch = LightPitch;
	bLightingSeeded = true;
}

void SUnrealCanvasScenePreview::ApplyLightDirection()
{
	// Yaw and pitch are two controls and one property on the scene, so both go together or the second
	// write undoes the first.
	if (Viewport.IsValid() && Viewport->GetPreviewScene().IsValid())
	{
		Viewport->GetPreviewScene()->SetLightDirection(FRotator(LightPitch, LightYaw, 0.f));
	}
}


bool SUnrealCanvasScenePreview::CanCaptureThumbnail() const
{
	// Both halves matter. Content, because a capture of the empty grey void is worse than no thumbnail --
	// it looks like a result that renders as nothing. An entry, because without one there is nowhere to
	// file it that anything will look.
	return IsShowingContent() && !CacheEntry.IsEmpty();
}

bool SUnrealCanvasScenePreview::CaptureThumbnail(FText& OutError)
{
	// The flash wraps the capture rather than sitting next to each caller, so it cannot disagree with the
	// outcome -- there are six ways for the body below to fail. Without it a capture is silent: the file
	// lands out of sight and the viewport does not change.
	const bool bCaptured = CaptureThumbnailInternal(OutError);
	FlashCapture(bCaptured);
	return bCaptured;
}

void SUnrealCanvasScenePreview::FlashCapture(bool bSuccess)
{
	bFlashFailed = !bSuccess;

	// Restarted rather than ignored if one is already running, so a failure landing during a success
	// flash can recolour it.
	FlashCurve = FCurveSequence();
	FlashCurve.AddCurve(0.f, bSuccess
		? UnrealCanvasScenePreviewDefs::FlashSuccessSeconds
		: UnrealCanvasScenePreviewDefs::FlashFailureSeconds);

	// Registers an active timer, so the fade animates without the widget ticking for another reason and
	// stops costing anything when it finishes.
	FlashCurve.Play(SharedThis(this));
}

EVisibility SUnrealCanvasScenePreview::GetFlashVisibility() const
{
	// Collapsed rather than transparent when idle: a full-bleed image still costs a draw per paint, and
	// a canvas can hold dozens of mesh tiles.
	return FlashCurve.IsPlaying() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FSlateColor SUnrealCanvasScenePreview::GetFlashColor() const
{
	// Linear fade from the peak. Gentle on purpose: a full-white frame reads as the viewer breaking.
	const float Remaining = 1.f - FlashCurve.GetLerp();
	const FLinearColor Tint = bFlashFailed
		? FLinearColor(1.f, 0.15f, 0.1f)
		: FLinearColor::White;
	const float Peak = bFlashFailed
		? UnrealCanvasScenePreviewDefs::FlashFailureAlpha
		: UnrealCanvasScenePreviewDefs::FlashSuccessAlpha;
	return FSlateColor(Tint.CopyWithNewOpacity(Remaining * Peak));
}

bool SUnrealCanvasScenePreview::CaptureThumbnailInternal(FText& OutError)
{
	if (!IsShowingContent())
	{
		OutError = NSLOCTEXT("Unreal Canvas", "CaptureNoContent", "Nothing is on screen to capture.");
		return false;
	}
	if (CacheEntry.IsEmpty())
	{
		OutError = NSLOCTEXT("Unreal Canvas", "CaptureNoEntry",
			"This result has no version to attach a thumbnail to.");
		return false;
	}

	const TSharedPtr<SUnrealCanvasSceneViewport> LiveViewport = Viewport;
	FViewport* SceneViewport = LiveViewport.IsValid() && LiveViewport->GetSceneViewport().IsValid()
		? LiveViewport->GetSceneViewport().Get()
		: nullptr;
	if (SceneViewport == nullptr)
	{
		OutError = NSLOCTEXT("Unreal Canvas", "CaptureNoViewport", "The preview viewport is not ready yet.");
		return false;
	}

	/**
	 * Drawn immediately before the read, and that is not belt-and-braces.
	 *
	 * The viewport renders on its own schedule, so its backbuffer holds whatever it last painted -- which
	 * on the frame a menu was clicked is quite possibly the frame before the user's last orbit. Capturing
	 * that gives a thumbnail one gesture out of date, which is the kind of wrong that looks like a
	 * flaky feature rather than a stale read.
	 */
	SceneViewport->Draw();

	TArray<FColor> Pixels;
	if (!SceneViewport->ReadPixels(Pixels) || Pixels.IsEmpty())
	{
		OutError = NSLOCTEXT("Unreal Canvas", "CaptureReadFailed", "The viewport could not be read back.");
		return false;
	}

	const FIntPoint Size = SceneViewport->GetSizeXY();
	if (Size.X <= 0 || Size.Y <= 0 || Pixels.Num() < Size.X * Size.Y)
	{
		OutError = NSLOCTEXT("Unreal Canvas", "CaptureBadSize", "The viewport returned an unusable image.");
		return false;
	}

	// Opaque, because a viewport read carries whatever alpha the scene left behind -- and a thumbnail
	// written with a zero alpha channel decodes to a fully transparent PNG that every viewer then draws
	// as nothing at all.
	for (FColor& Pixel : Pixels)
	{
		Pixel.A = 255;
	}

	FImage Image;
	Image.Init(Size.X, Size.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	FMemory::Memcpy(Image.RawData.GetData(), Pixels.GetData(), Size.X * Size.Y * sizeof(FColor));

	// The SAME path builder the reader uses. Building it here instead would agree with FindStillImage
	// exactly until either moved, and then fail silently: written, never found, node unchanged.
	const FString Destination = FUnrealCanvasResultCache::Get().MakeStillImagePathForEntry(CacheEntry);
	if (Destination.IsEmpty())
	{
		OutError = NSLOCTEXT("Unreal Canvas", "CaptureNoRoot",
			"No Unreal Canvas storage root is configured, so there is nowhere to save a thumbnail.");
		return false;
	}

	TArray64<uint8> Png;
	if (!FImageUtils::CompressImage(Png, TEXT("png"), Image)
		|| !FFileHelper::SaveArrayToFile(Png, *Destination))
	{
		OutError = FText::Format(
			NSLOCTEXT("Unreal Canvas", "CaptureWriteFailed", "Could not write the thumbnail to {0}."),
			FText::FromString(Destination));
		return false;
	}

	// Nothing to invalidate: FindStillImage stats the filesystem on every call, and the cache's
	// memoisation is of TRANSCODES rather than of still lookups -- so the next tile to ask finds this.
	UE_LOGF(LogUnrealCanvasViewers, Log, "[UnrealCanvasViewers] Captured thumbnail for %ls -> %ls",
		*CacheEntry, *Destination);
	return true;
}

void SUnrealCanvasScenePreview::SetLightIntensity(float Intensity)
{
	LightIntensity = Intensity;
	if (Viewport.IsValid() && Viewport->GetPreviewScene().IsValid())
	{
		Viewport->GetPreviewScene()->SetLightBrightness(LightIntensity);
	}
}

void SUnrealCanvasScenePreview::SetLightYaw(float Degrees)
{
	LightYaw = Degrees;
	ApplyLightDirection();
}

void SUnrealCanvasScenePreview::SetLightPitch(float Degrees)
{
	LightPitch = Degrees;
	ApplyLightDirection();
}

void SUnrealCanvasScenePreview::SetRecentered(bool bInRecentered)
{
	bRecentered = bInRecentered;
	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid())
	{
		Viewport->GetUnrealCanvasClient()->SetRecentered(bInRecentered);
	}
}

bool SUnrealCanvasScenePreview::SupportsSkeletonControls() const
{
	if (!Viewport.IsValid() || !Viewport->GetUnrealCanvasClient().IsValid())
	{
		return false;
	}
	const IUnrealCanvasSceneContent* Showing = Viewport->GetUnrealCanvasClient()->ShowingHandler();
	return Showing && Showing->SupportsSkeletonControls();
}

void SUnrealCanvasScenePreview::SetShowMesh(bool bShow)
{
	bShowMesh = bShow;
	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid())
	{
		Viewport->GetUnrealCanvasClient()->SetShowMesh(bShow);
	}
}

void SUnrealCanvasScenePreview::SetShowSkeleton(bool bShow)
{
	bShowSkeleton = bShow;
	if (Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid())
	{
		Viewport->GetUnrealCanvasClient()->SetShowSkeleton(bShow);
	}
}

/**
 * Answer from the content, not from the flag -- and fall back to the flag only when there is no
 * content yet.
 *
 * These two are what the control bar publishes as `checked`, which makes them the assertion every
 * gate on the skeleton toggles ultimately reads. Returning `bShowMesh` directly would have made that
 * assertion circular: the setter writes the member first and forwards second, so a forward that
 * reached nothing -- no viewport, a handler that does not support skeleton controls, a component
 * dropped between resolve and click -- still reads back exactly as a working one. That is not
 * hypothetical; it is the shape the Surface toggle was in while it looked correct on every channel
 * and left the mesh on screen.
 *
 * The fallback is the honest answer rather than a hedge. Before anything resolves there is no content
 * to ask, and `bShowMesh` is precisely what `Apply` will hand the component when it arrives, so the
 * flag *is* the state -- it just stops being the authority the moment something is showing.
 */
bool SUnrealCanvasScenePreview::IsShowingMesh() const
{
	const IUnrealCanvasSceneContent* Showing = Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid()
		? Viewport->GetUnrealCanvasClient()->ShowingHandler() : nullptr;
	return Showing ? Showing->IsShowingMesh() : bShowMesh;
}

bool SUnrealCanvasScenePreview::IsShowingSkeleton() const
{
	const IUnrealCanvasSceneContent* Showing = Viewport.IsValid() && Viewport->GetUnrealCanvasClient().IsValid()
		? Viewport->GetUnrealCanvasClient()->ShowingHandler() : nullptr;
	return Showing ? Showing->IsShowingSkeleton() : bShowSkeleton;
}

/**
 * What this viewer offers, described rather than named -- see IUnrealCanvasPreviewControls.
 *
 * The two skeleton entries are listed unconditionally and gated by `IsAvailable`, which is not a
 * detail: whether the thing on screen has a skeleton is decided by the *import*, which finishes long
 * after this list was handed to the host, and stepping from a rigged version to an unrigged one
 * changes the answer without rebuilding anything. A list that answered by omission would be right
 * only at the instants nobody was looking.
 *
 * There is deliberately no `Frame` entry, though framing is obviously offered. It belongs to
 * `IUnrealCanvasNavigablePreview::ResetNavigation`, which the host already renders as a shared "Reset view"
 * button next to the zoom readout for every viewer -- publishing it here as well would put two buttons
 * that call the same function on one row, and would make the 3D viewer the one place where "back to
 * the default view" is spelled differently from the image viewer.
 *
 * `Recenter` is a toggle rather than an action because recentring is a state the content stays in --
 * unlike framing, which the next orbit undoes.
 *
 * Deviation from the web viewer, deliberate: there is no **mesh-opacity slider**. The web fades the
 * surface so bones underneath show through; here `SkeletalDebugRendering::DrawBones` draws in
 * `SDPG_Foreground`, so they already do, with the mesh fully opaque. The fade itself has no
 * code-only implementation in UE -- an imported opaque material cannot be made translucent at
 * runtime, and the one engine material carrying an `Opacity` scalar (`PhAT_UnselectedMaterial`) is
 * used by PhAT on PDI primitives rather than as a skeletal override, so it almost certainly lacks
 * `MATUSAGE_SkeletalMesh` and asking for it would make UE silently modify and dirty a shipped engine
 * asset (and it is flat-coloured, so it would throw the mesh's texture away). The honest path is a
 * two-node translucent skinned material authored in this plugin's Content folder (`M_UnrealCanvasMeshFade`),
 * which is content work, not code -- so the slider is deferred rather than faked.
 */
TArray<FUnrealCanvasPreviewControl> SUnrealCanvasScenePreview::GetPreviewControls()
{
	// Captured weak: the host outlives nothing here, but the closures are handed out and there is no
	// contract saying it drops them when this widget dies.
	TWeakPtr<SUnrealCanvasScenePreview> WeakSelf = SharedThis(this);

	auto Alive = [WeakSelf]() -> TSharedPtr<SUnrealCanvasScenePreview> { return WeakSelf.Pin(); };

	TArray<FUnrealCanvasPreviewControl> Controls;

	FUnrealCanvasPreviewControl& Recenter = Controls.AddDefaulted_GetRef();
	Recenter.Id = TEXT("Recenter");
	Recenter.Label = LOCTEXT("SceneRecenter", "Recenter");
	Recenter.ToolTip = LOCTEXT("SceneRecenterTip", "Centre the content on the origin, base at the floor");
	Recenter.Kind = EUnrealCanvasPreviewControlKind::Toggle;
	Recenter.IsAvailable = [Alive]() { TSharedPtr<SUnrealCanvasScenePreview> S = Alive(); return S && S->IsShowingContent(); };
	Recenter.IsChecked = [Alive]() { TSharedPtr<SUnrealCanvasScenePreview> S = Alive(); return S && S->IsRecentered(); };
	Recenter.SetChecked = [Alive](bool b) { if (TSharedPtr<SUnrealCanvasScenePreview> S = Alive()) { S->SetRecentered(b); } };

	auto HasSkeleton = [Alive]() { TSharedPtr<SUnrealCanvasScenePreview> S = Alive(); return S && S->SupportsSkeletonControls(); };

	FUnrealCanvasPreviewControl& Bones = Controls.AddDefaulted_GetRef();
	Bones.Id = TEXT("Bones");
	Bones.Label = LOCTEXT("SceneBones", "Bones");
	Bones.ToolTip = LOCTEXT("SceneBonesTip", "Draw the skeleton over the mesh");
	Bones.Kind = EUnrealCanvasPreviewControlKind::Toggle;
	Bones.IsAvailable = HasSkeleton;
	Bones.IsChecked = [Alive]() { TSharedPtr<SUnrealCanvasScenePreview> S = Alive(); return S && S->IsShowingSkeleton(); };
	Bones.SetChecked = [Alive](bool b) { if (TSharedPtr<SUnrealCanvasScenePreview> S = Alive()) { S->SetShowSkeleton(b); } };

	FUnrealCanvasPreviewControl& Surface = Controls.AddDefaulted_GetRef();
	Surface.Id = TEXT("Surface");
	Surface.Label = LOCTEXT("SceneSurface", "Surface");
	Surface.ToolTip = LOCTEXT("SceneSurfaceTip", "Draw the mesh itself, or only the skeleton");
	Surface.Kind = EUnrealCanvasPreviewControlKind::Toggle;
	Surface.IsAvailable = HasSkeleton;
	Surface.IsChecked = [Alive]() { TSharedPtr<SUnrealCanvasScenePreview> S = Alive(); return S && S->IsShowingMesh(); };
	Surface.SetChecked = [Alive](bool b) { if (TSharedPtr<SUnrealCanvasScenePreview> S = Alive()) { S->SetShowMesh(b); } };

	/**
	 * "Set as thumbnail". The server has no renderer for a `.glb`, so a 3D result only has a picture
	 * if somebody captured one.
	 *
	 * An Action rather than a Toggle -- it does something once, and its effect is a file. Hidden rather
	 * than greyed when there is nothing to capture: the reason would be about storage layout, not about
	 * anything the user did.
	 */
	FUnrealCanvasPreviewControl& Thumbnail = Controls.AddDefaulted_GetRef();
	Thumbnail.Id = TEXT("SetThumbnail");
	Thumbnail.Label = LOCTEXT("SceneSetThumbnail", "Set as Thumbnail");
	Thumbnail.ToolTip = LOCTEXT("SceneSetThumbnailTip",
		"Save this view as the node's thumbnail for this version.");
	Thumbnail.Kind = EUnrealCanvasPreviewControlKind::Action;
	Thumbnail.IsAvailable = [Alive]()
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S && S->CanCaptureThumbnail();
	};
	Thumbnail.Execute = [Alive]()
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		if (!S)
		{
			return;
		}

		FText Error;
		if (!S->CaptureThumbnail(Error))
		{
			// Said out loud. A capture that silently does nothing is indistinguishable from one that
			// worked but whose thumbnail is not being looked for -- and those need different fixes.
			FNotificationInfo Info(Error);
			Info.ExpireDuration = 5.f;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	};

	/**
	 * KEY LIGHT: the same three knobs, ranges and words as the hole-punch viewport's "Key Light" section
	 * (`UnrealCanvasHolePunchViewport.cpp`), which shipped these first.
	 *
	 * Matched deliberately rather than designed again. Two 3D previews in one product that light their
	 * subject differently, or call the same control two different things, is worse than either choice on
	 * its own -- and a first pass here offered pitch alone over half the range, having reasoned that
	 * camera orbit made direction redundant. It does not: orbiting moves the eye and the key light with
	 * it, so the relationship a user wants to change is the one thing orbiting cannot change.
	 *
	 * (The web has no equivalent -- `MeshViewer.tsx` hardcodes an ambient at 1.8, two directionals and a
	 * studio environment. So this is UE-side product behaviour being brought across, not a port.)
	 */
	auto HasScene = [Alive]() { TSharedPtr<SUnrealCanvasScenePreview> S = Alive(); return S && S->IsShowingContent(); };

	/**
	 * The distance-scaled fly speed, as a control that tells the truth about THIS viewport. The engine's
	 * own toggle is a global shared with the level viewport, and this viewport starts scaled whatever it
	 * says -- so without a control here that would be hidden behaviour. Answered by asking the live
	 * client, not by reporting what was set.
	 */
	FUnrealCanvasPreviewControl& SpeedScaling = Controls.AddDefaulted_GetRef();
	SpeedScaling.Id = TEXT("DistanceScaledCameraSpeed");
	SpeedScaling.Label = LOCTEXT("SceneSpeedScaling", "Speed by Distance");
	SpeedScaling.ToolTip = LOCTEXT("SceneSpeedScalingTip",
		"Fly speed scales with how far the camera is from the subject, so one speed suits a small "
		"prop and a large scene alike.");
	SpeedScaling.Kind = EUnrealCanvasPreviewControlKind::Toggle;
	SpeedScaling.IsAvailable = HasScene;
	SpeedScaling.IsChecked = [Alive]()
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S && S->IsDistanceScaledCameraSpeed();
	};
	SpeedScaling.SetChecked = [Alive](bool b)
	{
		if (TSharedPtr<SUnrealCanvasScenePreview> S = Alive()) { S->SetDistanceScaledCameraSpeed(b); }
	};

	FUnrealCanvasPreviewControl& Intensity = Controls.AddDefaulted_GetRef();
	Intensity.Id = TEXT("LightIntensity");
	Intensity.Label = LOCTEXT("SceneLightIntensity", "Intensity");
	Intensity.ToolTip = LOCTEXT("SceneLightIntensityTip", "Key light brightness.");
	Intensity.Kind = EUnrealCanvasPreviewControlKind::Slider;
	Intensity.MinValue = 0.f;
	Intensity.MaxValue = 20.f;
	Intensity.IsAvailable = HasScene;
	Intensity.GetValue = [Alive]() -> float
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S ? S->GetLightIntensity() : 0.f;
	};
	Intensity.SetValue = [Alive](float V) { if (TSharedPtr<SUnrealCanvasScenePreview> S = Alive()) { S->SetLightIntensity(V); } };
	Intensity.GetDefaultValue = [Alive]() -> float
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S ? S->GetDefaultLightIntensity() : 0.f;
	};

	FUnrealCanvasPreviewControl& Direction = Controls.AddDefaulted_GetRef();
	Direction.Id = TEXT("LightYaw");
	Direction.Label = LOCTEXT("SceneLightYaw", "Direction");
	Direction.ToolTip = LOCTEXT("SceneLightYawTip", "Key light direction around the subject, in degrees.");
	Direction.Kind = EUnrealCanvasPreviewControlKind::Slider;
	Direction.MinValue = -180.f;
	Direction.MaxValue = 180.f;
	Direction.IsAvailable = HasScene;
	Direction.GetValue = [Alive]() -> float
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S ? S->GetLightYaw() : 0.f;
	};
	Direction.SetValue = [Alive](float V) { if (TSharedPtr<SUnrealCanvasScenePreview> S = Alive()) { S->SetLightYaw(V); } };
	Direction.GetDefaultValue = [Alive]() -> float
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S ? S->GetDefaultLightYaw() : 0.f;
	};

	FUnrealCanvasPreviewControl& Elevation = Controls.AddDefaulted_GetRef();
	Elevation.Id = TEXT("LightPitch");
	Elevation.Label = LOCTEXT("SceneLightPitch", "Elevation");
	Elevation.ToolTip = LOCTEXT("SceneLightPitchTip", "Key light elevation above the subject, in degrees.");
	Elevation.Kind = EUnrealCanvasPreviewControlKind::Slider;
	Elevation.MinValue = -90.f;
	Elevation.MaxValue = 90.f;
	Elevation.IsAvailable = HasScene;
	Elevation.GetValue = [Alive]() -> float
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S ? S->GetLightPitch() : 0.f;
	};
	Elevation.SetValue = [Alive](float V) { if (TSharedPtr<SUnrealCanvasScenePreview> S = Alive()) { S->SetLightPitch(V); } };
	Elevation.GetDefaultValue = [Alive]() -> float
	{
		TSharedPtr<SUnrealCanvasScenePreview> S = Alive();
		return S ? S->GetDefaultLightPitch() : 0.f;
	};

	return Controls;
}

FText SUnrealCanvasScenePreview::GetStatusText() const
{
	switch (State)
	{
	case EUnrealCanvasScenePreviewState::Converting:
		return LOCTEXT("SceneConverting", "importing…");

	case EUnrealCanvasScenePreviewState::Missing:
		return LOCTEXT("SceneMissing", "file missing");

	case EUnrealCanvasScenePreviewState::Failed:
		return LOCTEXT("SceneFailed", "cannot import");

	case EUnrealCanvasScenePreviewState::NoHash:
		// Names the reason, because "no preview" would send someone to look at the importer, and the
		// importer is fine -- the result simply is not in the content-addressed store.
		return LOCTEXT("SceneNoHash", "no content hash");

	case EUnrealCanvasScenePreviewState::NoSlot:
		// Silent when a poster frame is standing in, because then there is nothing wrong to report: the
		// tile is showing the result, exactly as the web's cell does for an unselected container. The
		// caption is for the case with nothing to show, where an empty box would read as a tile that
		// never loaded -- which is how the cap was reported in the first place.
		if (bHasStandIn)
		{
			return FText::GetEmpty();
		}

		// Says the cap, not just that something went wrong: the number is the actionable part, and it
		// is a cvar away from being different.
		return FText::Format(
			LOCTEXT("SceneNoSlot", "3D preview paused ({0} viewer limit)"),
			FText::AsNumber(FUnrealCanvasLiveMediaBudget::GetMaxConcurrent()));

	default:
		return FText::GetEmpty();
	}
}

void SUnrealCanvasScenePreview::EnsureStandIn()
{
	if (bStandInResolved || !StandInFactory || !StandInHost.IsValid())
	{
		return;
	}

	const FUnrealCanvasStandIn StandIn = StandInFactory();

	// Settled means "asking again cannot change the answer", which is not the same as "a widget came
	// back": a result with no recorded still is settled and empty, and must not be re-resolved on the
	// next second's retry. A pending one is the opposite -- the poster frame is being converted
	// server-side, so leaving this false is what gives it a second chance.
	bStandInResolved = !StandIn.bPending;

	if (StandIn.Widget.IsValid())
	{
		StandInHost->SetContent(StandIn.Widget.ToSharedRef());
		bHasStandIn = true;
	}
}

EVisibility SUnrealCanvasScenePreview::GetStandInVisibility() const
{
	// NoSlot only. `Converting`, `Failed`, `Missing` and `NoHash` are all states the caption should own:
	// the first resolves itself, and the rest are real problems that a poster frame would hide behind a
	// picture of an asset the viewer cannot actually mount.
	return bHasStandIn && State == EUnrealCanvasScenePreviewState::NoSlot
		? EVisibility::HitTestInvisible
		: EVisibility::Collapsed;
}

EVisibility SUnrealCanvasScenePreview::GetStatusVisibility() const
{
	// Shown whenever there is something to say, including over a live viewport: `Converting` can hold
	// a stale asset from the previous version while the new one imports.
	return GetStatusText().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

#undef LOCTEXT_NAMESPACE
