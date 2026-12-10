// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasHolePunchViewport.h"

#include "AdvancedPreviewScene.h"
#include "AdvancedPreviewSceneMenus.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "CameraController.h"
#include "CanvasTypes.h"
#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "EditorViewportClient.h"
#include "Engine/StaticMesh.h"
// GaussianSplat plugin Internal/ headers — reachable because UnrealCanvasBridge is
// an engine-scoped module. Direct includes bind unambiguously to the
// GaussianSplat plugin's types (NanoGS declares a same-named component class;
// never resolve these classes by short name).
#if UNREALCANVAS_HAS_GSPLAT
#include "GaussianSplat.h"
#include "GaussianSplatComponent.h"
#endif
#include "Factories/Factory.h"
#include "Framework/Application/SlateApplication.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "UnrealCanvasHolePunchBinding.h"
#include "HolePunch/UnrealCanvasPunchContentHandler.h"
#include "HolePunch/UnrealCanvasPunchFrameCapture.h"
#include "HolePunch/UnrealCanvasPunchFraming.h"
#include "HolePunch/UnrealCanvasPunchMediaKinds.h"
#include "HolePunch/UnrealCanvasPunchMeshViews.h"
#include "HolePunch/UnrealCanvasPunchPreviewScene.h"
#include "HitProxies.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Preferences/PersonaOptions.h"
#include "SkeletalDebugRendering.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "UObject/StrongObjectPtr.h"
#include "ViewportToolbar/UnrealEdViewportToolbar.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasHolePunchView, Log, All);

/** Mesh shown in the hole-punch preview. Live-swappable from the console so
 *  the render can be compared against the same asset's editor. */
static TAutoConsoleVariable<FString> CVarUnrealCanvasHolePunchMeshPath(
	TEXT("UnrealCanvas.HolePunch.MeshPath"),
	TEXT("/Engine/EditorMeshes/EditorShaderBall.EditorShaderBall"),
	TEXT("Static mesh object path previewed by the hole-punch viewport. Applied within ~0.5s of change."));

/** Camera speed for the punched viewport, in the 5.7 continuous-speed system
 *  (FEditorViewportCameraSpeedSettings.CurrentSpeed — this is what WASD
 *  flight actually consumes; the old 1-8 setting is deprecated and did not
 *  tame flight in testing). 1.0 = editor default. */
static TAutoConsoleVariable<float> CVarUnrealCanvasHolePunchCameraSpeedScale(
	TEXT("UnrealCanvas.HolePunch.CameraSpeedScale"),
	0.25f,
	TEXT("Camera speed for the hole-punch viewport, relative to the editor default 1.0. Affects WASD flight. Applied within ~0.5s."));

/** Console mirrors of the toolbar's Skeleton submenu toggles (change-detected,
 *  so the toolbar and the console can both drive the same state). */
static TAutoConsoleVariable<bool> CVarUnrealCanvasHolePunchShowSkeleton(
	TEXT("UnrealCanvas.HolePunch.ShowSkeleton"),
	false,
	TEXT("Bone overlay for skeletal content in the hole-punch viewport. Applied within ~0.5s."));

static TAutoConsoleVariable<bool> CVarUnrealCanvasHolePunchShowMesh(
	TEXT("UnrealCanvas.HolePunch.ShowMesh"),
	true,
	TEXT("Draw the skeletal mesh surface in the hole-punch viewport (false = bones only). Applied within ~0.5s."));

namespace PunchFraming = UE::UnrealCanvas::PunchFraming;

/** Unlit-translucent ghost material for the skeletal "surface opacity"
 *  slider, built in code: none of the engine's stock translucent debug
 *  materials both carries the skeletal-mesh usage flag and renders a clean
 *  constant color (ClothMaterial tints by vertex color; DebugEditorMaterial
 *  would need a usage-flag edit that dirties engine content). Transient,
 *  compiled once on first use. */
static UMaterial* GetUnrealCanvasPunchGhostMaterial()
{
	static TStrongObjectPtr<UMaterial> Ghost;
	if (!Ghost.IsValid())
	{
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("UnrealCanvasPunchGhostMaterial")),
			RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->BlendMode = BLEND_Translucent;
		M->SetShadingModel(MSM_Unlit);
		M->SetUsageByFlag(MATUSAGE_SkeletalMesh, true);
		M->TwoSided = false;

		UMaterialExpressionVectorParameter* Color = NewObject<UMaterialExpressionVectorParameter>(M);
		Color->ParameterName = TEXT("Color");
		Color->DefaultValue = FLinearColor(0.35f, 0.36f, 0.38f, 1.0f);
		UMaterialExpressionScalarParameter* Opacity = NewObject<UMaterialExpressionScalarParameter>(M);
		Opacity->ParameterName = TEXT("Opacity");
		Opacity->DefaultValue = 0.3f;

		UMaterialEditorOnlyData* EditorOnly = M->GetEditorOnlyData();
		EditorOnly->ExpressionCollection.Expressions.Add(Color);
		EditorOnly->ExpressionCollection.Expressions.Add(Opacity);
		EditorOnly->EmissiveColor.Connect(0, Color);
		EditorOnly->Opacity.Connect(0, Opacity);
		M->PostEditChange();
		Ghost.Reset(M);
	}
	return Ghost.Get();
}

// ── Built-in punch content handlers (Topic 2) ───────────────────────────────
// Each owns its scene component(s) and keep-alive asset reference; the client
// is a router. Adding a display kind = registering another factory (any
// module) — no client changes.

#if UNREALCANVAS_HAS_GSPLAT
class FUnrealCanvasSplatPunchHandler final : public IUnrealCanvasPunchContentHandler
{
public:
	explicit FUnrealCanvasSplatPunchHandler(FAdvancedPreviewScene& InScene) : Scene(&InScene) {}

	virtual bool CanApply(UObject* Asset) const override { return Cast<UGaussianSplat>(Asset) != nullptr; }

	virtual void Apply(UObject* Asset) override
	{
		UGaussianSplat* Splat = CastChecked<UGaussianSplat>(Asset);
		KeepAlive = TStrongObjectPtr<UGaussianSplat>(Splat);
		if (!Component)
		{
			Component = NewObject<UGaussianSplatComponent>(GetTransientPackage(), NAME_None, RF_Transient);
			// Asset must be set BEFORE registration — the view extension
			// early-outs on a null asset at OnRegister.
			Component->Asset = Splat;
			Scene->AddComponent(Component, FTransform::Identity);
		}
		else
		{
			Component->Asset = Splat;
			Component->ReregisterComponent();
		}
		Component->SetVisibility(true);
	}

	virtual void Hide() override
	{
		if (Component && Component->IsVisible())
		{
			Component->SetVisibility(false);
		}
		KeepAlive.Reset(); // release so LRU eviction can reclaim
	}

	virtual bool IsShowing() const override { return KeepAlive.IsValid() && Component && Component->IsVisible(); }
	virtual FBoxSphereBounds GetVisibleBounds() const override
	{
		// The component is a scene component with no bounds of its own (a point at its origin); the asset knows
		// where its splats are. All of them are framed, as Unreal Canvas's web viewer frames a splat, so a capture
		// of a whole scene is first seen from outside, like an object.
		if (Component && KeepAlive.IsValid() && KeepAlive->GetBounds().IsValid)
		{
			return FBoxSphereBounds(FBox(KeepAlive->GetBounds())).TransformBy(Component->GetComponentTransform());
		}
		return Component ? Component->Bounds : FBoxSphereBounds(FVector::ZeroVector, FVector(50.0), 50.0);
	}
	virtual bool WantsSplatEnvironment() const override { return true; }
	virtual float GetFramingDistanceMultiplier() const override { return 1.6f; }

private:
	FAdvancedPreviewScene* Scene = nullptr;
	UGaussianSplatComponent* Component = nullptr; // rooted by FPreviewScene once added
	TStrongObjectPtr<UGaussianSplat> KeepAlive;   // pre-registration GC root
};
#endif // UNREALCANVAS_HAS_GSPLAT

/** Shared recenter math: XY centered on origin, bounds bottom at Z=0 — a
 *  COMPONENT offset, so skeleton/bones move with the mesh (unlike the import
 *  path's vertex rewrite). OFF restores the as-authored identity. */
static FVector UnrealCanvasPunchRecenterOffset(bool bRecenter, const FBoxSphereBounds& B)
{
	return bRecenter
		? FVector(-B.Origin.X, -B.Origin.Y, -(B.Origin.Z - B.BoxExtent.Z))
		: FVector::ZeroVector;
}

/** The other meshes of cache entry Key's import, as ApplyAssetViaHandlers takes them. False when
 *  one of the entry's assets does not load: showing the rest would draw an incomplete import. */
static bool LoadEntryParts(const UUnrealCanvasAssetConversionCache& Cache, const FString& Key, TArray<UObject*>& OutParts)
{
	TArray<UStaticMesh*> Meshes;
	const bool bLoaded = Cache.LoadEntryMeshParts(Key, Meshes);
	OutParts = TArray<UObject*>(Meshes);
	return bLoaded;
}

/** Draws every slot with Material, or the mesh's own materials when null. */
static void UnrealCanvasPunchOverrideMaterials(UMeshComponent* Component, UMaterialInterface* Material)
{
	if (!Component)
	{
		return;
	}
	Component->EmptyOverrideMaterials();
	if (Material)
	{
		for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
		{
			Component->SetMaterial(Slot, Material);
		}
	}
	Component->MarkRenderStateDirty();
}

class FUnrealCanvasStaticMeshPunchHandler final : public IUnrealCanvasPunchContentHandler
{
public:
	explicit FUnrealCanvasStaticMeshPunchHandler(FAdvancedPreviewScene& InScene) : Scene(&InScene) {}

	virtual bool CanApply(UObject* Asset) const override { return Cast<UStaticMesh>(Asset) != nullptr; }

	virtual void Apply(UObject* Asset) override
	{
		ApplyParts(Asset, {});
	}

	virtual void ApplyParts(UObject* Asset, TConstArrayView<UObject*> Parts) override
	{
		KeepAlive.Reset();
		TArray<UStaticMesh*> Meshes = { CastChecked<UStaticMesh>(Asset) };
		for (UObject* Part : Parts)
		{
			if (UStaticMesh* PartMesh = Cast<UStaticMesh>(Part))
			{
				Meshes.Add(PartMesh);
			}
		}
		for (int32 Index = 0; Index < Meshes.Num(); ++Index)
		{
			if (!Components.IsValidIndex(Index))
			{
				UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
				Scene->AddComponent(Component, FTransform::Identity);
				Components.Add(Component);
			}
			KeepAlive.Emplace(Meshes[Index]);
			Components[Index]->SetStaticMesh(Meshes[Index]);
			UnrealCanvasPunchOverrideMaterials(Components[Index], OverrideMaterial);
			Components[Index]->SetVisibility(true);
		}
		// Components of a previous import with more parts.
		for (int32 Index = Meshes.Num(); Index < Components.Num(); ++Index)
		{
			Components[Index]->SetVisibility(false);
			Components[Index]->SetStaticMesh(nullptr);
		}
		ShownCount = Meshes.Num();
		ApplyRecenter();
	}

	virtual void Hide() override
	{
		// The components let go of the meshes too, so cache eviction can reclaim every part.
		for (UStaticMeshComponent* Component : Components)
		{
			if (Component->IsVisible())
			{
				Component->SetVisibility(false);
			}
			Component->SetStaticMesh(nullptr);
		}
		ShownCount = 0;
		KeepAlive.Reset();
	}

	virtual bool IsShowing() const override { return !KeepAlive.IsEmpty() && Components.Num() > 0 && Components[0]->IsVisible(); }
	virtual FBoxSphereBounds GetVisibleBounds() const override
	{
		if (Components.IsEmpty())
		{
			return FBoxSphereBounds(FVector::ZeroVector, FVector(50.0), 50.0);
		}
		FBoxSphereBounds Bounds = Components[0]->Bounds;
		for (int32 Index = 1; Index < ShownCount; ++Index)
		{
			Bounds = Bounds + Components[Index]->Bounds;
		}
		return Bounds;
	}
	virtual void SetRecentered(bool bInRecentered) override
	{
		bRecentered = bInRecentered;
		ApplyRecenter();
	}
	virtual void SetOverrideMaterial(UMaterialInterface* InMaterial) override
	{
		OverrideMaterial = InMaterial;
		for (UStaticMeshComponent* Component : Components)
		{
			UnrealCanvasPunchOverrideMaterials(Component, OverrideMaterial);
		}
	}

private:
	/** One offset from the parts' combined bounds, so they stay in place relative to each other. */
	void ApplyRecenter()
	{
		FBox Box(ForceInit);
		for (int32 Index = 0; Index < ShownCount; ++Index)
		{
			if (const UStaticMesh* Mesh = Components[Index]->GetStaticMesh())
			{
				Box += Mesh->GetBounds().GetBox();
			}
		}
		if (!Box.IsValid)
		{
			return;
		}
		const FVector Offset = UnrealCanvasPunchRecenterOffset(bRecentered, FBoxSphereBounds(Box));
		for (int32 Index = 0; Index < ShownCount; ++Index)
		{
			Components[Index]->SetRelativeLocation(Offset);
		}
	}

	FAdvancedPreviewScene* Scene = nullptr;
	/** The primary first, then the other parts; the scene keeps them alive. */
	TArray<UStaticMeshComponent*> Components;
	int32 ShownCount = 0;
	TArray<TStrongObjectPtr<UObject>> KeepAlive;
	bool bRecentered = false;
	UMaterialInterface* OverrideMaterial = nullptr; // owned by the viewport client
};

class FUnrealCanvasSkeletalMeshPunchHandler final : public IUnrealCanvasPunchContentHandler
{
public:
	explicit FUnrealCanvasSkeletalMeshPunchHandler(FAdvancedPreviewScene& InScene) : Scene(&InScene) {}

	virtual bool CanApply(UObject* Asset) const override { return Cast<USkeletalMesh>(Asset) != nullptr; }

	virtual void Apply(UObject* Asset) override
	{
		USkeletalMesh* Mesh = CastChecked<USkeletalMesh>(Asset);
		KeepAlive = TStrongObjectPtr<UObject>(Mesh);
		if (!Component)
		{
			// The debug component (Persona's own preview class): bone
			// transforms feed the client's Draw() overlay.
			Component = NewObject<UDebugSkelMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
			Component->SetSkeletalMesh(Mesh);
			Scene->AddComponent(Component, FTransform::Identity);
		}
		else
		{
			Component->SetSkeletalMesh(Mesh);
		}
		// This resets the slots the ghost opacity also writes; the client
		// re-applies the ghost after every Apply (ApplyAssetViaHandlers).
		UnrealCanvasPunchOverrideMaterials(Component, OverrideMaterial);
		// The Mesh toggle is component visibility (bones-only when off);
		// honor the current preference for newly applied content too.
		Component->SetVisibility(bShowMesh);
		ApplyRecenter();
	}

	virtual void Hide() override
	{
		if (Component && Component->IsVisible())
		{
			Component->SetVisibility(false);
		}
		KeepAlive.Reset();
	}

	/** Ownership, not visibility: the Mesh toggle hides the component while
	 *  bones keep drawing, and F must still frame the skeleton. */
	virtual bool IsShowing() const override { return KeepAlive.IsValid() && Component != nullptr; }
	virtual FBoxSphereBounds GetVisibleBounds() const override
	{
		return Component ? Component->Bounds : FBoxSphereBounds(FVector::ZeroVector, FVector(50.0), 50.0);
	}
	virtual void SetRecentered(bool bInRecentered) override
	{
		bRecentered = bInRecentered;
		ApplyRecenter();
	}
	virtual void SetOverrideMaterial(UMaterialInterface* InMaterial) override
	{
		OverrideMaterial = InMaterial;
		UnrealCanvasPunchOverrideMaterials(Component, OverrideMaterial);
	}
	virtual bool SupportsSkeletonControls() const override { return true; }
	virtual void SetShowMesh(bool bShow) override
	{
		bShowMesh = bShow;
		if (Component && KeepAlive.IsValid())
		{
			Component->SetVisibility(bShow);
		}
	}
	virtual UDebugSkelMeshComponent* GetDebugSkelComponent() const override { return Component; }

private:
	void ApplyRecenter()
	{
		if (Component && Component->GetSkeletalMeshAsset())
		{
			Component->SetRelativeLocation(UnrealCanvasPunchRecenterOffset(bRecentered, Component->GetSkeletalMeshAsset()->GetBounds()));
		}
	}

	FAdvancedPreviewScene* Scene = nullptr;
	UDebugSkelMeshComponent* Component = nullptr;
	TStrongObjectPtr<UObject> KeepAlive;
	bool bRecentered = false;
	bool bShowMesh = true;
	UMaterialInterface* OverrideMaterial = nullptr; // owned by the viewport client
};

void UE::UnrealCanvas::HolePunch::EnsureBuiltInContentHandlersRegistered()
{
	static bool bRegistered = false;
	if (bRegistered)
	{
		return;
	}
	bRegistered = true;
#if UNREALCANVAS_HAS_GSPLAT
	FUnrealCanvasPunchHandlerRegistry::Register(TEXT("splat"),
		[](FAdvancedPreviewScene& Scene) -> TSharedRef<IUnrealCanvasPunchContentHandler> { return MakeShared<FUnrealCanvasSplatPunchHandler>(Scene); });
#endif
	FUnrealCanvasPunchHandlerRegistry::Register(TEXT("mesh"),
		[](FAdvancedPreviewScene& Scene) -> TSharedRef<IUnrealCanvasPunchContentHandler> { return MakeShared<FUnrealCanvasStaticMeshPunchHandler>(Scene); });
	FUnrealCanvasPunchHandlerRegistry::Register(TEXT("mesh"),
		[](FAdvancedPreviewScene& Scene) -> TSharedRef<IUnrealCanvasPunchContentHandler> { return MakeShared<FUnrealCanvasSkeletalMeshPunchHandler>(Scene); });
}

/** Interactive preview client: the punched widget is hit-testable, so editor
 *  viewport navigation applies inside the rect (fly, or orbit when the node asks
 *  for it: ApplyNav) while everything outside stays with the browser.
 *  Selection still works because the probe only punches ALREADY-selected
 *  nodes: the selecting click lands on the DOM before any overlay exists. */
class FUnrealCanvasHolePunchViewportClient : public FEditorViewportClient
{
public:
	FUnrealCanvasHolePunchViewportClient(
		FUnrealCanvasPunchPreviewScene* InPreviewScene,
		const TWeakPtr<SEditorViewport>& InWidget,
		TWeakObjectPtr<UUnrealCanvasHolePunchBinding> InBinding,
		int32 InSlot)
		: FEditorViewportClient(nullptr, InPreviewScene, InWidget)
		, Binding(InBinding)
		, Slot(InSlot)
		, AdvScene(InPreviewScene)
	{
		SetRealtime(true);

		// Level-viewport navigation (RMB-look + WASD fly, Alt+LMB orbit, wheel
		// dolly) until the node asks for orbit (ApplyNav). Gentler default speed
		// via CVar.
		ApplyCameraSpeed();

		// Seed the toggles from the console (launch ExecCmds land before
		// panel creation); afterwards the poll only reacts to changes.
		bShowSkeleton = LastCVarShowSkeleton = CVarUnrealCanvasHolePunchShowSkeleton.GetValueOnGameThread();
		bShowMesh = LastCVarShowMesh = CVarUnrealCanvasHolePunchShowMesh.GetValueOnGameThread();
		ApplyFOV();

		// The HDRI backdrop sphere never shows: 3D content sits in the neutral
		// grey void (its image-based lighting stays). The floor still follows
		// the splat/mesh presentation.
		ApplyEnvironmentVisibility();

		// The pulsing the first round exposed: auto-exposure kept re-adapting
		// as the view moved. Preview content wants a locked exposure.
		ExposureSettings.bFixed = true;
		ExposureSettings.FixedEV100 = PunchFraming::FixedEV100;

		MeshComponent = NewObject<UStaticMeshComponent>();
		InPreviewScene->AddComponent(MeshComponent, FTransform::Identity);
		ApplyMeshPath(CVarUnrealCanvasHolePunchMeshPath.GetValueOnGameThread());

		// Display handlers from the registry: UnrealCanvasBridge built-ins plus any
		// other module's registrations. "uasset" is a reference view, not a
		// conversion kind — it displays through the same handler pool.
		UE::UnrealCanvas::HolePunch::EnsureBuiltInContentHandlersRegistered();
		for (const FString& ViewKind : FUnrealCanvasPunchHandlerRegistry::GetViewKinds())
		{
			if (const TArray<FUnrealCanvasPunchHandlerRegistry::FFactory>* Factories = FUnrealCanvasPunchHandlerRegistry::Find(ViewKind))
			{
				for (const FUnrealCanvasPunchHandlerRegistry::FFactory& Factory : *Factories)
				{
					Handlers.Add(Factory(*InPreviewScene));
				}
			}
		}

		// Async conversion completions from the cache subsystem.
		if (GEditor)
		{
			if (UUnrealCanvasAssetConversionCache* Cache = GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>())
			{
				EntryReadyHandle = Cache->OnEntryReady.AddRaw(this, &FUnrealCanvasHolePunchViewportClient::HandleCacheEntryReady);
			}
		}
		if (UUnrealCanvasHolePunchBinding* B = Binding.Get())
		{
			ContentChangedHandle = B->OnContentChanged.AddRaw(this, &FUnrealCanvasHolePunchViewportClient::HandleContentChanged);
			LightChangedHandle = B->OnLightChanged.AddRaw(this, &FUnrealCanvasHolePunchViewportClient::ApplyPageLight);
			FocusRequestedHandle = B->OnFocusRequested.AddRaw(this, &FUnrealCanvasHolePunchViewportClient::FocusOnContent);
		}
	}

	virtual ~FUnrealCanvasHolePunchViewportClient() override
	{
		if (UUnrealCanvasHolePunchBinding* EB = ExtraBinding())
		{
			EB->ClearSlotContentState(Slot, ClientId);
		}
		if (UUnrealCanvasHolePunchBinding* B = Binding.Get())
		{
			if (ContentChangedHandle.IsValid())
			{
				B->OnContentChanged.Remove(ContentChangedHandle);
			}
			if (LightChangedHandle.IsValid())
			{
				B->OnLightChanged.Remove(LightChangedHandle);
			}
			if (FocusRequestedHandle.IsValid())
			{
				B->OnFocusRequested.Remove(FocusRequestedHandle);
			}
		}
		if (EntryReadyHandle.IsValid() && GEditor)
		{
			if (UUnrealCanvasAssetConversionCache* Cache = GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>())
			{
				Cache->OnEntryReady.Remove(EntryReadyHandle);
			}
		}
	}

	virtual void Tick(float DeltaSeconds) override
	{
		if (FPlatformTime::Seconds() < NewContentDrawUntilSeconds)
		{
			RequestRealTimeFrames(2);
		}
		// A viewport that cannot draw (never sized, every window hidden) must not hold its content back for good.
		if (IsFirstDrawPending() && FPlatformTime::Seconds() - PendingReadySinceSeconds > FirstDrawWaitSeconds)
		{
			UE_LOGF(LogUnrealCanvasHolePunchView, Log, "punch: no frame drawn %.0f ms after content was ready, showing it anyway",
				(FPlatformTime::Seconds() - PendingReadySinceSeconds) * 1000.0);
			AdoptStandInCamera();
			PublishContentReady();
		}
		FEditorViewportClient::Tick(DeltaSeconds);
		ProcessContent(DeltaSeconds);
		RefitOnResize();
		PublishLeaderCamera();
		PublishLinkedCamera();
	}

	/** Followers take their camera as they draw. The editor ticks its
	 *  viewport clients newest first, so taking it at tick time drew them one
	 *  frame behind while the camera moved; every client draws after every tick. */
	virtual void Draw(FViewport* InViewport, FCanvas* Canvas) override
	{
		FollowLeaderCamera();
		FollowLinkedCamera();
		// The content's first frame is drawn from the page's latest stand-in camera, however late it came, and a
		// wipe's other side draws from it too.
		if (InViewport == Viewport && IsFirstDrawPending())
		{
			AdoptStandInCamera();
			PublishLeaderCamera();
		}
		FEditorViewportClient::Draw(InViewport, Canvas);
		// The render target now holds this content, so the punch may show it. Revealed any earlier, it shows the
		// last frame drawn, which is the previous content (a card showing the mesh of the card selected before it).
		// A hit-proxy pass (mouse picking) or a draw into another viewport (a high-resolution screenshot) leaves
		// that target as it was.
		if (InViewport == Viewport && !Canvas->IsHitTesting())
		{
			bContentDrawn = true;
			if (IsFirstDrawPending())
			{
				PublishContentReady();
			}
		}
	}

	/** Linked surfaces (same link key) share one camera with no leader: a
	 *  client that moved its own camera (a drag, the wheel, framing new
	 *  content) publishes it, and the others take it in Draw. */
	void PublishLinkedCamera()
	{
		UUnrealCanvasHolePunchBinding* B = Binding.Get();
		if (!B || CurrentLink.IsEmpty())
		{
			return;
		}
		if (bAdoptLinkedCamera)
		{
			// Content that loads after the others takes their camera instead
			// of moving every surface to its own framing. The punch's own
			// surface (the first tile, the left pane) always frames: whichever
			// loaded first would otherwise set the view for all.
			const UUnrealCanvasHolePunchBinding::FLinkCamera* Linked = B->FindLinkCamera(CurrentLink);
			if (Linked && Linked->Publisher != ClientId && Slot != 0)
			{
				AppliedLinkSeq = 0;
				return;
			}
			bAdoptLinkedCamera = false;
		}
		const FVector Location = PlainViewLocation();
		const FRotator Rotation = PlainViewRotation();
		const FVector LookAt = GetLookAtLocation();
		if (Location.Equals(LastLinkedLocation, 0.01) && Rotation.Equals(LastLinkedRotation, 0.01f)
			&& LookAt.Equals(LastLinkedLookAt, 0.01) && FMath::IsNearlyEqual(ViewFOV, LastLinkedFOV))
		{
			return;
		}
		UUnrealCanvasHolePunchBinding::FLeaderCamera Camera;
		Camera.Location = Location;
		Camera.Rotation = Rotation;
		Camera.LookAt = LookAt;
		Camera.FOV = ViewFOV;
		Camera.bValid = true;
		B->PublishLinkCamera(CurrentLink, Camera, ClientId);
		RememberLinkedCamera();
		if (const UUnrealCanvasHolePunchBinding::FLinkCamera* Linked = B->FindLinkCamera(CurrentLink))
		{
			AppliedLinkSeq = Linked->Seq;
		}
	}

	void FollowLinkedCamera()
	{
		const UUnrealCanvasHolePunchBinding* B = Binding.Get();
		if (!B || CurrentLink.IsEmpty())
		{
			return;
		}
		const UUnrealCanvasHolePunchBinding::FLinkCamera* Linked = B->FindLinkCamera(CurrentLink);
		if (!Linked || Linked->Publisher == ClientId || Linked->Seq <= AppliedLinkSeq || !Linked->Camera.bValid)
		{
			return;
		}
		// The camera taken is a plain view (PlainViewRotation).
		ToggleOrbitCamera(false);
		SetViewLocation(Linked->Camera.Location);
		SetViewRotation(Linked->Camera.Rotation);
		SetLookAtLocation(Linked->Camera.LookAt);
		AimPivotAheadInOrbit();
		ViewFOV = Linked->Camera.FOV;
		AppliedLinkSeq = Linked->Seq;
		bAdoptLinkedCamera = false;
		RememberLinkedCamera();
	}

	/** The camera the link last agreed on, so only a move of this client's own publishes. */
	void RememberLinkedCamera()
	{
		LastLinkedLocation = PlainViewLocation();
		LastLinkedRotation = PlainViewRotation();
		LastLinkedLookAt = GetLookAtLocation();
		LastLinkedFOV = ViewFOV;
	}

	/** A mesh wipe's two viewports share one camera: slot 0 publishes its
	 *  view every tick (its tick applies the mouse), and slot 1 takes it in Draw. */
	void PublishLeaderCamera()
	{
		UUnrealCanvasHolePunchBinding* B = Binding.Get();
		if (Slot != 0 || !B)
		{
			return;
		}
		UUnrealCanvasHolePunchBinding::FLeaderCamera Camera;
		Camera.Location = PlainViewLocation();
		Camera.Rotation = PlainViewRotation();
		Camera.LookAt = GetLookAtLocation();
		Camera.FOV = ViewFOV;
		Camera.bValid = true;
		B->SetLeaderCamera(Camera);
	}

	void FollowLeaderCamera()
	{
		const UUnrealCanvasHolePunchBinding* B = Binding.Get();
		if (Slot != 1 || !B || !B->GetLeaderCamera().bValid)
		{
			return;
		}
		const UUnrealCanvasHolePunchBinding::FLeaderCamera& Camera = B->GetLeaderCamera();
		// A plain view, while a drag on this side would keep it in orbit form.
		ToggleOrbitCamera(false);
		SetViewLocation(Camera.Location);
		SetViewRotation(Camera.Rotation);
		SetLookAtLocation(Camera.LookAt);
		AimPivotAheadInOrbit();
		ViewFOV = Camera.FOV;
	}

	/** The binding whose content state (ready, failed) this client reports
	 *  to: slot 0's. A wipe's slot 1 only reads the rect. */
	UUnrealCanvasHolePunchBinding* OwnedBinding() const
	{
		return Slot == 0 ? Binding.Get() : nullptr;
	}

	/** The binding a wipe's B side or an extra surface (slot 1+) reports its
	 *  content state to. */
	UUnrealCanvasHolePunchBinding* ExtraBinding() const
	{
		return Slot >= 1 ? Binding.Get() : nullptr;
	}

	/** New content: not ready until it is applied (slot 0's curtain, a later
	 *  slot's cover), whatever the previous content was. It is a new attempt
	 *  too, so an earlier failure of the same signature no longer stands. */
	void ResetContentReady()
	{
		PendingReadySig.Reset();
		bContentDrawn = false;
		if (UUnrealCanvasHolePunchBinding* B = OwnedBinding())
		{
			B->ClearContentReady();
			B->ClearContentFailedSignature(CurrentSig);
		}
		else if (UUnrealCanvasHolePunchBinding* EB = ExtraBinding())
		{
			EB->SetSlotContentState(Slot, ClientId, CurrentSig, false);
		}
	}

	/** Content is applied and waits for its first frame before it counts as ready. The viewport keeps drawing
	 *  meanwhile, hidden or not (SUnrealCanvasHolePunchViewport::IsVisible). */
	bool IsFirstDrawPending() const
	{
		return !PendingReadySig.IsEmpty();
	}

	/** All content reaction lives here, invoked from Tick AND from the
	 *  binding's OnContentChanged (SetRect, game thread, always running) —
	 *  the widget only ticks while painted, and revealing requires
	 *  content-ready, so a tick-only design deadlocks hidden punches on new
	 *  content. Delegate calls pass DeltaSeconds=0 (debounce/poll timers only
	 *  advance from real ticks). */
	void HandleContentChanged() { ProcessContent(0.0f); }

	void ProcessContent(float DeltaSeconds)
	{
		LeaveOrbitBetweenDrags();

		// React to the punched surface's content EVERY tick (string compares)
		// — the floor/HDRI flip must land while the settle-gate still hides
		// the punch, or maximizing a splat flashes the mesh environment.
		FUnrealCanvasHolePunchRect Latest;
		if (const UUnrealCanvasHolePunchBinding* B = Binding.Get())
		{
			Latest = B->GetLatest();
		}
		if (Slot == 1)
		{
			// A mesh wipe's B side resolves the second artifact through the
			// same path as A; no second artifact, no content.
			Latest = UUnrealCanvasHolePunchBinding::WipeSideB(Latest);
		}
		else if (Slot >= 2)
		{
			// One of the extra surfaces (a compare grid's tile, a split's pane).
			FUnrealCanvasHolePunchRect Surface;
			const UUnrealCanvasHolePunchBinding* B = Binding.Get();
			Latest = (B && B->GetSurfaceInSlot(Slot, Surface)) ? Surface : FUnrealCanvasHolePunchRect();
		}
		if (Latest.Link != CurrentLink)
		{
			CurrentLink = Latest.Link;
			AppliedLinkSeq = 0;
			bAdoptLinkedCamera = true;
		}
		const FString& View = Latest.View;
		const FString Sig = UUnrealCanvasHolePunchBinding::MakeSignature(Latest);

		// Kinds the overlay's 2D media tier owns are not this client's business:
		// SUnrealCanvasHolePunchMedia readies and fails their signatures itself. Without
		// this they reach the unknown-view branch below, which MarkContentFailed()s
		// them and collapses the panel's maximized arm.
		if (FUnrealCanvasPunchMediaKinds::Contains(View))
		{
			// The scene is dormant while another tier draws, so the splat/mesh
			// presentation debounce has nothing to settle. The applied content is
			// forgotten too: the media tier moves content-ready to its own
			// signature, so coming back to the same 3D content must re-resolve
			// and mark it ready again (a cache hit), and a conversion still in
			// flight must not land and claim content-ready for a surface that
			// now shows a video.
			NonSplatViewSeconds = 0.0f;
			RememberCamera();
			CurrentSig.Reset();
			PendingKey.Reset();
			return;
		}

		// "Center mesh at ground" is presentation state, not content identity:
		// track it outside the signature and re-seat the component transform
		// the moment the web toggle flips (instant, no re-import, no reframe —
		// the user keeps their camera and watches the mesh shift).
		bWantRecenter = Latest.bRecenter;
		if (bWantRecenter != bAppliedRecenter)
		{
			bAppliedRecenter = bWantRecenter;
			for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& H : Handlers)
			{
				H->SetRecentered(bWantRecenter);
			}
			// The content moved and the camera stays: a refit (RefitOnResize) would aim at where it was.
			Framing.Reset();
			StandInPlacement.Reset();
		}

		// The web View picker's map view is presentation state too: applied in
		// place, camera kept, outside the signature.
		if (Latest.Mode != AppliedMeshView)
		{
			AppliedMeshView = Latest.Mode;
			ApplyMeshView();
		}

		// So is the node's camera mode.
		if (Latest.Nav != AppliedNav)
		{
			AppliedNav = Latest.Nav;
			ApplyNav();
		}

		// And the page's light.
		ApplyPageLight();

		// Applied content shows once its first frame is drawn; until then the page's view still stands in for it.
		if (IsFirstDrawPending() && Sig == CurrentSig)
		{
			AdoptStandInCamera();
		}

		// Convergence guard: the punch only ticks while painted, and 1-2 frame
		// React remount gaps (view "") tick with transition state — display
		// state can change WITHOUT a signature edge (the CVar-poll placeholder
		// race that showed a shader ball over cached content). If the applied
		// content no longer matches what the unchanged signature promises,
		// drop the signature so the branch below re-resolves — a cache hit,
		// instant, and it reframes the camera.
		if (!CurrentSig.IsEmpty() && Sig == CurrentSig)
		{
			// Broken = a content view whose signature was applied, but no
			// handler is showing anything (keep-alive vanished, transition
			// race clobbered state). Handler ownership makes this structural:
			// the placeholder can no longer sit over real content because it
			// has no handler and content components are handler-private.
			const bool bContentView =
				View == TEXT("uasset") || UUnrealCanvasAssetConversionCache::FindConversionKind(View) != nullptr;
			// A failed signature shows nothing by design. Healing it would be a
			// new attempt (ResetContentReady clears the failure), so a remount
			// gap would convert it again behind the maximized curtain.
			const UUnrealCanvasHolePunchBinding* Owned = OwnedBinding();
			const bool bFailed = Owned && Owned->IsContentFailedForLatest();
			const bool bBroken = bContentView && !bFailed && ShowingHandler() == nullptr;
			// One heal attempt per signature: states whose INTENDED outcome
			// trips the ownership checks (the hashless-mesh placeholder, a
			// failed splat) must not re-resolve every tick.
			if (bBroken && Sig != LastHealedSig)
			{
				UE_LOGF(LogUnrealCanvasHolePunchView, Log, "punch content diverged from signature (%ls) — re-resolving", *View);
				LastHealedSig = Sig;
				// The same content comes back: it keeps the camera the user left it at.
				RememberCamera();
				CurrentSig.Reset();
			}
			// An extra surface's slot has a second writer, its media tier, which
			// clears the slot as the surface leaves a video. If that happened
			// while this client was hidden, its state is gone though its content
			// is not: re-resolve (a cache hit) so it is reported again. Another
			// 3D client in the slot is a rebuilt panel's (F11): taking it back
			// would swap the slot between the two every tick.
			const UUnrealCanvasHolePunchBinding* EB = ExtraBinding();
			const uint64 Holder = EB ? EB->GetSlotHolder(Slot) : ClientId;
			if (Slot >= 2 && Holder != ClientId && (Holder == 0 || (Holder & UUnrealCanvasHolePunchBinding::MediaClientBit) != 0))
			{
				RememberCamera();
				CurrentSig.Reset();
			}
		}

		if (const FUnrealCanvasConversionKindDesc* KindDesc = UUnrealCanvasAssetConversionCache::FindConversionKind(View))
		{
			NonSplatViewSeconds = 0.0f;
			// Presentation is a KIND property: splats are self-lit (floor and
			// environment off), meshes want the lighting profile. Flip BEFORE
			// any (possibly slow) import so the first visible frame matches.
			SetSplatEnvironment(KindDesc->bSplatEnvironment);

			if (Sig != CurrentSig)
			{
				RememberCamera();
				CurrentSig = Sig;
				AdoptPageCamera(Latest);
				PendingKey.Reset();
				ResetContentReady();

				UUnrealCanvasAssetConversionCache* Cache =
					GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
				if (Cache && UUnrealCanvasAssetConversionCache::IsValidArtifactHash(Latest.Hash))
				{
					FSoftObjectPath Primary;
					const UUnrealCanvasAssetConversionCache::EResolve Resolve =
						Cache->ResolveOrEnqueue(View, Latest.File, Latest.Hash, Primary);
					if (Resolve == UUnrealCanvasAssetConversionCache::EResolve::Hit)
					{
						// Cache hit: a package load, not an import. Class routing
						// happens in the handler pool — an asset no registered
						// handler accepts counts as a failed load below.
						UObject* Asset = Primary.TryLoad();
						TArray<UObject*> Parts;
						if (Asset && LoadEntryParts(*Cache, UUnrealCanvasAssetConversionCache::MakeKey(Latest.Hash, KindDesc->Recipe), Parts)
							&& ApplyAssetViaHandlers(Asset, Parts))
						{
							MarkContentReady();
							UE_LOGF(LogUnrealCanvasHolePunchView, Log, "%ls punch: cache hit, showing %ls (%ls)",
								*View, *Primary.ToString(), *Asset->GetClass()->GetName());
						}
						else if (Cache->IsMountSettling())
						{
							// The load raced the just-registered mount (loader
							// notices new mounts late on some engine versions).
							// The entry is fine: retry next tick without burning
							// the one-shot heal.
							CurrentSig.Reset();
						}
						else
						{
							// Likely written by a NEWER engine (the one direction
							// UE cannot read): drop the entry so the next resolve
							// regenerates at THIS version. One attempt per sig.
							Cache->NotifyLoadFailed(Latest.Hash, KindDesc->Recipe);
							if (Sig != LastHealedSig)
							{
								LastHealedSig = Sig;
								CurrentSig.Reset();
							}
							else
							{
								MarkContentFailed(); // heal exhausted
							}
						}
					}
					else if (Resolve == UUnrealCanvasAssetConversionCache::EResolve::Pending)
					{
						// Miss with an urgent conversion queued / in flight;
						// HandleCacheEntryReady applies it when it lands. The
						// curtain / thumbnail covers the wait.
						PendingKey = UUnrealCanvasAssetConversionCache::MakeKey(Latest.Hash, KindDesc->Recipe);
						PendingSig = Sig;
						UE_LOGF(LogUnrealCanvasHolePunchView, Log, "%ls punch: converting %ls (urgent)", *View, *PendingKey);
					}
					else
					{
						// Rejected: no job, no broadcast — waiting on OnEntryReady
						// would hang this signature forever. Graph punches stay on
						// the thumbnail; the maximized arm unmounts (failed).
						PendingKey.Reset();
						MarkContentFailed();
					}
				}
				else if (KindDesc->TransientImport)
				{
					// No blob hash (pre-run upload) and the kind supports a
					// transient preview. Ready ONLY on success: a failed import
					// must keep the punch hidden (thumbnail/curtain), not reveal
					// whatever the PREVIOUS content left in the scene.
					FString Error;
					UObject* Transient = KindDesc->TransientImport(Latest.File, Error);
					if (Transient && ApplyAssetViaHandlers(Transient))
					{
						MarkContentReady();
						UE_LOGF(LogUnrealCanvasHolePunchView, Log, "%ls punch: transient preview %ls", *View, *Latest.File);
					}
					else
					{
						UE_LOGF(LogUnrealCanvasHolePunchView, Warning, "%ls punch: transient import failed for %ls: %ls",
							*View, *Latest.File, *Error);
						MarkContentFailed();
					}
				}
				else
				{
					// Hash-less with no transient path for this kind: the
					// placeholder rather than a blocking import.
					ShowPlaceholderMesh();
					MarkContentReady();
					UE_LOGF(LogUnrealCanvasHolePunchView, Log, "%ls punch: no usable hash ('%ls') -> placeholder", *View, *Latest.Hash);
				}
			}
		}
		else if (View == TEXT("uasset"))
		{
			NonSplatViewSeconds = 0.0f;
			SetSplatEnvironment(false);

			// Ground truth: the punched surface references a UE asset
			// directly (meshInput with an Unreal source). Load it — no
			// conversion cache involvement while the reference resolves.
			if (Sig != CurrentSig)
			{
				RememberCamera();
				CurrentSig = Sig;
				AdoptPageCamera(Latest);
				PendingKey.Reset();
				ResetContentReady();
				UObject* Referenced = FSoftObjectPath(Latest.File).TryLoad();
				if (Referenced && ApplyAssetViaHandlers(Referenced))
				{
					MarkContentReady();
					UE_LOGF(LogUnrealCanvasHolePunchView, Log, "uasset punch: showing %ls", *Latest.File);
				}
				else
				{
					// Dangling reference (the /Game path only exists in the project
					// it was imported into) OR a class no handler displays (texture,
					// blueprint, ...). The result still HAS its artifact — serve
					// that from the conversion cache like any mesh.
					UE_LOGF(LogUnrealCanvasHolePunchView, Warning, "uasset punch: %ls %ls — falling back to cached artifact",
						*Latest.File, Referenced ? TEXT("has no display handler") : TEXT("not in this project"));
					UUnrealCanvasAssetConversionCache* Cache =
						GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
					// Route by the ARTIFACT's extension, not a hardcoded kind: a
					// splat-sourced uasset view resolved as "mesh" would be a
					// guaranteed terminal failure (the mesh importer only takes
					// .glb) despite a fully working splat kind being registered.
					const FUnrealCanvasConversionKindDesc* SrcKind =
						UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(FPaths::GetExtension(Latest.SrcFile));
					if (Cache && SrcKind && UUnrealCanvasAssetConversionCache::IsValidArtifactHash(Latest.Hash) && !Latest.SrcFile.IsEmpty())
					{
						FSoftObjectPath Primary;
						const UUnrealCanvasAssetConversionCache::EResolve Resolve =
							Cache->ResolveOrEnqueue(SrcKind->Kind, Latest.SrcFile, Latest.Hash, Primary);
						if (Resolve == UUnrealCanvasAssetConversionCache::EResolve::Hit)
						{
							UObject* Fallback = Primary.TryLoad();
							TArray<UObject*> Parts;
							if (Fallback && LoadEntryParts(*Cache, UUnrealCanvasAssetConversionCache::MakeKey(Latest.Hash, SrcKind->Recipe), Parts)
								&& ApplyAssetViaHandlers(Fallback, Parts))
							{
								MarkContentReady();
								UE_LOGF(LogUnrealCanvasHolePunchView, Log, "uasset punch: showing cached artifact %ls", *Primary.ToString());
							}
							else if (Cache->IsMountSettling())
							{
								CurrentSig.Reset(); // load raced the fresh mount — retry next tick
							}
							else
							{
								// Same newer-engine-package healing as the generic
								// path: drop the entry, one regenerate per sig.
								Cache->NotifyLoadFailed(Latest.Hash, SrcKind->Recipe);
								if (Sig != LastHealedSig)
								{
									LastHealedSig = Sig;
									CurrentSig.Reset();
								}
								else
								{
									MarkContentFailed(); // heal exhausted
								}
							}
						}
						else if (Resolve == UUnrealCanvasAssetConversionCache::EResolve::Pending)
						{
							PendingKey = UUnrealCanvasAssetConversionCache::MakeKey(
								Latest.Hash, SrcKind->Recipe);
							PendingSig = Sig;
							UE_LOGF(LogUnrealCanvasHolePunchView, Log, "uasset punch: converting fallback %ls (urgent)", *PendingKey);
						}
						else
						{
							// Rejected: no job, no broadcast. Mark failed so a maximized
							// punch unmounts instead of curtaining forever over a trapped
							// web surface.
							PendingKey.Reset();
							MarkContentFailed();
						}
					}
					else
					{
						// No fallback possible (no cache subsystem, invalid hash, or
						// no source artifact recorded): this signature can never
						// become ready — say so, or a maximized punch curtains
						// forever over a trapped web surface.
						UE_LOGF(LogUnrealCanvasHolePunchView, Warning, "uasset punch: no artifact fallback for %ls — content unavailable here", *Latest.File);
						MarkContentFailed();
					}
				}
			}
		}
		else
		{
			// Debounced: React remount gaps during maximize transitions
			// produce 1-2 frames of no target (view "") — flipping the scene
			// to mesh mode inside such a gap is what intermittently flashed
			// the HDRI + shader ball. Only leave splat presentation after the
			// non-splat view has held steady for a beat.
			NonSplatViewSeconds += DeltaSeconds;
			if (NonSplatViewSeconds > 0.25f)
			{
				// GENUINE no-target only: placeholder shader ball. A non-empty
				// unknown view means a web build newer than this plugin — keep
				// the previous content (curtain/thumbnail covers) and say so,
				// rather than flashing the placeholder over real content.
				if (View.IsEmpty())
				{
					SetSplatEnvironment(false);
					ShowPlaceholderMesh();
					if (Sig != CurrentSig)
					{
						RememberCamera();
						CurrentSig = Sig;
						PendingKey.Reset();
						// ONCE per signature change, like every other site:
						// MarkContentReady restores the saved camera, and a
						// per-tick call would stomp live navigation back to
						// the saved pose every frame.
						MarkContentReady();
					}
				}
				else if (Sig != CurrentSig)
				{
					CurrentSig = Sig;
					PendingKey.Reset();
					UE_LOGF(LogUnrealCanvasHolePunchView, Warning, "Unknown punch view kind '%ls' — plugin older than web build?", *View);
					// No handler will ever ready this signature; free the
					// maximized surface instead of curtaining it forever.
					MarkContentFailed();
				}
			}
		}

		// Console variables stay on the slow poll: every half second.
		MeshPollAccum += DeltaSeconds;
		if (MeshPollAccum > 0.5f)
		{
			MeshPollAccum = 0.0f;

			if (CVarUnrealCanvasHolePunchCameraSpeedScale.GetValueOnGameThread() != LastAppliedSpeed)
			{
				ApplyCameraSpeed();
			}
			// Skeleton toggles: react only to console CHANGES so the toolbar
			// can also drive the same flags without being stomped each poll.
			const bool bCVarSkeleton = CVarUnrealCanvasHolePunchShowSkeleton.GetValueOnGameThread();
			if (bCVarSkeleton != LastCVarShowSkeleton)
			{
				LastCVarShowSkeleton = bCVarSkeleton;
				if (bShowSkeleton != bCVarSkeleton)
				{
					ToggleShowSkeleton();
				}
			}
			const bool bCVarMesh = CVarUnrealCanvasHolePunchShowMesh.GetValueOnGameThread();
			if (bCVarMesh != LastCVarShowMesh)
			{
				LastCVarShowMesh = bCVarMesh;
				if (bShowMesh != bCVarMesh)
				{
					ToggleShowMesh();
				}
			}
			if (PunchFraming::GetConfiguredFOV() != LastAppliedFOV)
			{
				ApplyFOV();
			}
			// Placeholder-mesh CVar: only while no real content owns the
			// static-mesh component (a cached mesh must not be clobbered).
			// Ownership is checked directly (NativeMeshAsset) AND the view
			// must have been empty long enough to be a genuine no-target
			// state — a 1-2 frame remount gap hitting this poll boundary is
			// what intermittently swapped the shader ball over real content.
			if (View.IsEmpty() && NonSplatViewSeconds > 0.25f && ShowingHandler() == nullptr)
			{
				const FString Path = CVarUnrealCanvasHolePunchMeshPath.GetValueOnGameThread();
				if (Path != AppliedMeshPath)
				{
					ApplyMeshPath(Path);
				}
			}
		}
	}

	virtual FLinearColor GetBackgroundColor() const override
	{
		if (const UUnrealCanvasHolePunchBinding* B = Binding.Get())
		{
			const FUnrealCanvasHolePunchRect R = B->GetLatest();
			// 3D content sits in a neutral grey void (Blender-style): shapes
			// read better than on black, and splats keep their baked lighting
			// without an HDRI backdrop fighting them. Mesh views usually show
			// the backdrop anyway; this is what the Backdrop toggle reveals.
			if (R.View == TEXT("splat") || R.View == TEXT("mesh") || R.View == TEXT("uasset"))
			{
				return UUnrealCanvasHolePunchBinding::PunchBackgroundColor();
			}
			if (R.bHasBg)
			{
				return R.BgColor;
			}
		}
		return FLinearColor(0.02f, 0.024f, 0.036f);
	}

	/** PDI pass: bone overlay for skeletal content, same recipe as Persona's
	 *  FAnimationViewportClient::DrawMeshBones (bones draw through the mesh,
	 *  so placement is inspectable without hiding it). */
	virtual void Draw(const FSceneView* InView, FPrimitiveDrawInterface* PDI) override
	{
		FEditorViewportClient::Draw(InView, PDI);

		const IUnrealCanvasPunchContentHandler* Controls = SkeletonControlsHandler();
		UDebugSkelMeshComponent* SkeletalComponent = Controls ? Controls->GetDebugSkelComponent() : nullptr;
		if (!bShowSkeleton || !SkeletalComponent || SkeletalComponent->GetNumDrawTransform() == 0)
		{
			return;
		}

		const int32 NumTransforms = SkeletalComponent->GetNumDrawTransform();
		TArray<FTransform> WorldTransforms;
		WorldTransforms.AddUninitialized(NumTransforms);
		TArray<FLinearColor> BoneColors;
		BoneColors.AddUninitialized(NumTransforms);

		const TArray<FBoneIndexType>& DrawBoneIndices = SkeletalComponent->GetDrawBoneIndices();
		for (int32 Index = 0; Index < DrawBoneIndices.Num(); ++Index)
		{
			const int32 BoneIndex = DrawBoneIndices[Index];
			WorldTransforms[BoneIndex] =
				SkeletalComponent->GetDrawTransform(BoneIndex) * SkeletalComponent->GetComponentTransform();
			BoneColors[BoneIndex] = SkeletalComponent->GetBoneColor(BoneIndex);
		}

		const UPersonaOptions* Options = GetDefault<UPersonaOptions>();
		FSkelDebugDrawConfig DrawConfig;
		DrawConfig.BoneDrawMode = EBoneDrawMode::All;
		DrawConfig.BoneDrawSize = 1.0f;
		DrawConfig.bAddHitProxy = false; // view-only: no bone selection here
		DrawConfig.bForceDraw = false;
		DrawConfig.bUseMultiColorAsDefaultColor = Options->bShowBoneColors;
		DrawConfig.DefaultBoneColor = Options->DefaultBoneColor;
		DrawConfig.AffectedBoneColor = Options->AffectedBoneColor;
		DrawConfig.SelectedBoneColor = Options->SelectedBoneColor;
		DrawConfig.ParentOfSelectedBoneColor = Options->ParentOfSelectedBoneColor;

		SkeletalDebugRendering::DrawBones(
			PDI,
			SkeletalComponent->GetComponentLocation(),
			DrawBoneIndices,
			SkeletalComponent->GetReferenceSkeleton(),
			WorldTransforms,
			/*InSelectedBones*/ TArray<int32>(),
			BoneColors,
			/*HitProxies*/ TArray<TRefCountPtr<HHitProxy>>(),
			DrawConfig);
	}

	/** Skeletal content owns the display (the toolbar gates on this). Keyed on
	 *  the kept-alive asset's class, NOT component visibility — the Mesh
	 *  toggle hides the component while bones keep drawing. */
	bool HasSkeletalContent() const
	{
		return SkeletonControlsHandler() != nullptr;
	}

	void ToggleShowSkeleton()
	{
		bShowSkeleton = !bShowSkeleton;
		Invalidate();
	}

	bool IsShowingSkeleton() const { return bShowSkeleton; }

	void ToggleShowMesh()
	{
		bShowMesh = !bShowMesh;
		// Component visibility, not bDrawMesh: Nanite skinned meshes bypass
		// GetDynamicMeshElements entirely, so bDrawMesh reads as dead there.
		// The handler hides the component; bones draw from its transforms
		// regardless of visibility.
		if (IUnrealCanvasPunchContentHandler* Controls = SkeletonControlsHandler())
		{
			Controls->SetShowMesh(bShowMesh);
		}
		Invalidate();
	}

	bool IsShowingMesh() const { return bShowMesh; }

	/** Skeletal surface opacity: 1 = the mesh's own materials; below 1 every
	 *  slot swaps to a shared unlit-translucent ghost MID so the bone overlay
	 *  reads through the surface (parity with the web viewer's slider). */
	float GetGhostOpacity() const { return GhostOpacity; }
	void SetGhostOpacity(float InOpacity)
	{
		GhostOpacity = FMath::Clamp(InOpacity, 0.05f, 1.0f);
		ApplyGhostOpacity();
	}

	void ApplyGhostOpacity()
	{
		const IUnrealCanvasPunchContentHandler* Controls = SkeletonControlsHandler();
		UDebugSkelMeshComponent* Component = Controls ? Controls->GetDebugSkelComponent() : nullptr;
		// The UV checker view owns the slots while it shows; ApplyMeshView
		// re-asserts the ghost when it ends.
		if (!Component || bViewUVChecker)
		{
			return;
		}
		if (GhostOpacity >= 0.999f)
		{
			Component->EmptyOverrideMaterials();
		}
		else
		{
			if (!GhostMID)
			{
				GhostMID.Reset(UMaterialInstanceDynamic::Create(GetUnrealCanvasPunchGhostMaterial(), GetTransientPackage()));
			}
			GhostMID->SetScalarParameterValue(TEXT("Opacity"), GhostOpacity);
			for (int32 SlotIdx = 0; SlotIdx < Component->GetNumMaterials(); ++SlotIdx)
			{
				Component->SetMaterial(SlotIdx, GhostMID.Get());
			}
		}
		Component->MarkRenderStateDirty();
		Invalidate();
	}

	/** Navigates as the node's camera mode asks. Orbit locks the camera to orbiting
	 *  its look-at point, the content's center once framed, or after flying the point
	 *  straight ahead at the content's depth: left-drag orbits, middle-drag pans,
	 *  right-drag and the wheel dolly. Fly ("" too) is the level viewport's navigation.
	 *  EnableCameraLock would also move the camera to the editor's default orbit, so
	 *  the lock is set here and the view kept. */
	void ApplyNav()
	{
		const bool bWasLocked = bCameraLock;
		bCameraLock = AppliedNav == TEXT("orbit");
		LeaveOrbitBetweenDrags();
		if (!bWasLocked)
		{
			AimPivotAtContentDepth();
		}
		// Orbit does not run the flight camera, so a glide left from Fly, or a trackpad pinch
		// made in Orbit, would wait to move the camera when Fly returns.
		GetCameraController()->ResetVelocity();
		GestureMoveForwardBackwardImpulse = 0.0f;
	}

	/** The editor keeps a locked camera as an orbit around its look-at point, while
	 *  the punch reads and sets the view as a plain one (framing, remembered and
	 *  linked cameras). Outside a drag the view goes back to plain, as the level
	 *  editor's does once an Alt-orbit ends; the next orbit drag converts it again. */
	void LeaveOrbitBetweenDrags()
	{
		if (bIsTracking)
		{
			return;
		}
		if (bUsingOrbitCamera)
		{
			ToggleOrbitCamera(false);
		}
		if (bAimPivotAfterDrag)
		{
			bAimPivotAfterDrag = false;
			AimPivotAtContentDepth();
		}
	}

	/** The view's rotation in plain form, also during an orbit drag, when the
	 *  editor keeps it in orbit form: what other surfaces and the camera memory take. */
	FRotator PlainViewRotation() const
	{
		return bUsingOrbitCamera ? GetViewTransform().ComputeOrbitMatrix().InverseFast().Rotator() : GetViewRotation();
	}

	/** The view's location in plain form, as PlainViewRotation. */
	FVector PlainViewLocation() const
	{
		return bUsingOrbitCamera ? GetViewTransform().ComputeOrbitMatrix().InverseFast().GetOrigin() : GetViewLocation();
	}

	/** In Orbit the pivot is the point straight ahead, at the distance the look-at point was, as the web viewers
	 *  carry their pivot while flying: fly navigation never moves the look-at point, so a camera left by Fly
	 *  (a saved, linked or wipe camera taken here) would orbit wherever the view last framed. */
	void AimPivotAheadInOrbit()
	{
		if (!bCameraLock)
		{
			return;
		}
		const FVector Location = PlainViewLocation();
		const double Distance = FMath::Max(FVector::Dist(Location, GetLookAtLocation()), MinPivotDistance);
		SetLookAtLocation(Location + PlainViewRotation().Vector() * Distance);
	}

	/** Orbit taking over from Fly: the pivot is the point straight ahead at the depth of the content's center, as
	 *  the web viewers put theirs, so the view turns around the content wherever the flight left the camera. At the
	 *  look-at distance (AimPivotAheadInOrbit) when the content's center is not ahead. */
	void AimPivotAtContentDepth()
	{
		if (!bCameraLock)
		{
			return;
		}
		// In a drag the view is in orbit form, where a new look-at point would move the camera: aimed when it ends.
		if (bUsingOrbitCamera)
		{
			bAimPivotAfterDrag = true;
			return;
		}
		FBoxSphereBounds Bounds;
		float Multiplier = 0.0f;
		GetContentFraming(Bounds, Multiplier);
		const FVector Location = PlainViewLocation();
		const FVector Forward = PlainViewRotation().Vector();
		const double Depth = FVector::DotProduct(Bounds.Origin - Location, Forward);
		if (Depth <= 0.0)
		{
			AimPivotAheadInOrbit();
			return;
		}
		SetLookAtLocation(Location + Forward * FMath::Max(Depth, MinPivotDistance));
	}

	/** The editor's orbit-around-selection preference orbits around the
	 *  selection's pivot, which the punch's scene never has, and otherwise around
	 *  whatever point it orbited last: the content's look-at point instead. */
	virtual bool GetPivotForOrbit(FVector& OutPivot) const override
	{
		OutPivot = GetLookAtLocation();
		return true;
	}

	/** Renders the content in the web's map view (UnrealCanvasPunchMeshViews): a
	 *  buffer visualization, the Unlit view mode, edges over the lit surface, or
	 *  the UV checker in every slot. Lit for "" and for ids this build does not draw. */
	void ApplyMeshView()
	{
		const FUnrealCanvasPunchMeshView* View = UnrealCanvasPunchMeshViews::Find(AppliedMeshView);
		if (View && !View->BufferVisualization.IsNone())
		{
			ChangeBufferVisualizationMode(View->BufferVisualization);
		}
		else
		{
			SetViewMode(View && View->bUnlit ? VMI_Unlit : VMI_Lit);
		}
		bViewMeshEdges = View && View->bMeshEdges;
		EngineShowFlags.SetMeshEdges(bMeshEdges || bViewMeshEdges);
		bViewUVChecker = View && View->bUVChecker;
		if (bViewUVChecker && !UVCheckerMaterial)
		{
			UVCheckerMaterial.Reset(UnrealCanvasPunchMeshViews::NewUVCheckerMaterial());
		}
		UMaterialInterface* Override = bViewUVChecker ? UVCheckerMaterial.Get() : nullptr;
		for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& H : Handlers)
		{
			H->SetOverrideMaterial(Override);
		}
		ApplyGhostOpacity();
		Invalidate();
	}

	void ApplyFOV()
	{
		LastAppliedFOV = PunchFraming::GetConfiguredFOV();
		ViewFOV = PunchFraming::GetFOV();
		Invalidate();
	}

private:
	/** Lights the view with the page's light, else the profile's, and floors it to match. */
	void ApplyLight()
	{
		if (AdvScene)
		{
			AdvScene->SetKeyLight(PageLight.IsSet() ? TOptional<FUnrealCanvasPunchKeyLight>(PageLight->Key) : TOptional<FUnrealCanvasPunchKeyLight>());
			Invalidate();
		}
		ApplyFloorVisibility();
	}

	/** Lights the view as the page's light says, the primary rect's for every slot (FUnrealCanvasHolePunchRect::
	 *  Light), when it changes, and with the profile's light again once the page sends none. Also called as the light
	 *  arrives (the binding's OnLightChanged): ApplyLight invalidates the view, which a throttled editor needs before
	 *  it draws it. */
	void ApplyPageLight()
	{
		const UUnrealCanvasHolePunchBinding* B = Binding.Get();
		if (!B)
		{
			return;
		}
		const TOptional<FUnrealCanvasPunchLight> Light = B->GetLatest().Light;
		if (Light == PageLight)
		{
			return;
		}
		PageLight = Light;
		ApplyLight();
	}

	void ApplyMeshPath(const FString& Path)
	{
		AppliedMeshPath = Path;
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
		if (!Mesh)
		{
			// Fall back to a mesh every engine build carries.
			Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		}
		if (!Mesh || !MeshComponent)
		{
			return;
		}
		MeshComponent->SetStaticMesh(Mesh);
		ApplyMeshRecenter(bWantRecenter);

		// Frame the orbit camera from the component's world bounds (identity
		// transform unless recentered, so the render stays 1:1 comparable
		// with the asset editor's).
		FrameBounds(MeshComponent->Bounds, 2.3f, /*bFromFront*/ true);
	}

	/** Mirror the web "Center mesh at ground" import preference as a display
	 *  transform: XY centered on origin, bounds bottom at Z=0. Applied as a
	 *  COMPONENT offset, so it is safe for skeletal meshes too — mesh,
	 *  skeleton, and the bone overlay (which multiplies by the component
	 *  transform) all move together. (The import path's skeletal exclusion is
	 *  about recenterGlb shifting VERTICES, which desyncs the skin — a
	 *  different operation.) Splats are untouched. Recomputed per mesh; OFF
	 *  restores the as-authored identity transform. */
	void ApplyMeshRecenter(bool bRecenter)
	{
		bAppliedRecenter = bRecenter;
		// Content recentering is handler-owned (SetRecentered); the CVar
		// placeholder ball stays as-authored.
	}

public:
	/** Capture the viewport's current UE render to a PNG under the project's
	 *  Saved dir; returns the absolute path ("" on failure). Game thread. */
	FString CaptureToFile()
	{
		if (!Viewport)
		{
			return FString();
		}
		TArray<FColor> Pixels;
		if (!Viewport->ReadPixels(Pixels) || Pixels.Num() == 0)
		{
			return FString();
		}
		// Scene alpha is not meaningful here; force opaque.
		for (FColor& Px : Pixels)
		{
			Px.A = 255;
		}
		const FIntPoint Size = Viewport->GetSizeXY();
		IImageWrapperModule& ImageModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
		const TSharedPtr<IImageWrapper> Png = ImageModule.CreateImageWrapper(EImageFormat::PNG);
		if (!Png.IsValid() || !Png->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8))
		{
			return FString();
		}
		const TArray64<uint8> Data = Png->GetCompressed();
		const FString Path = FPaths::ConvertRelativePathToFull(
			FPaths::ProjectSavedDir() / TEXT("UnrealCanvasHolePunch") /
			FString::Printf(TEXT("capture_%s.png"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"))));
		// CreateFileWriter does NOT create intermediate directories: on a fresh
		// project every capture would silently return "".
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree=*/true);
		if (!FFileHelper::SaveArrayToFile(Data, *Path))
		{
			return FString();
		}
		UE_LOGF(LogUnrealCanvasHolePunchView, Log, "Captured punched render: %ls (%dx%d)", *Path, Size.X, Size.Y);
		return Path;
	}

	/** The punched viewport's current render as a JPEG data URL for the
	 *  probe's freeze-frame. Scene render-target ReadPixels — NOT a Slate
	 *  widget screenshot (those crop wrong inside the punch's
	 *  constraint-canvas geometry). The toolbar overlay is not in the RT,
	 *  which is why the toolbar hides on inline punches: the freeze must
	 *  match the live pixels. Ready-gated: returns "" until the current
	 *  signature's content applied. JPEG: ~5-10x smaller than PNG across the
	 *  CEF string hop, no alpha needed. */
	void CaptureFrame(TFunction<void(const FString&)> Done)
	{
		// Ready-gated: the probe caches this as the freeze-frame for the
		// CURRENT signature. Before content-ready the RT still shows the
		// PREVIOUS content — caching that under the new signature painted
		// stale content into surfaces whose punch never reveals (e.g. a splat
		// on a build without splat support: the "horse in the sandman node").
		if (const UUnrealCanvasHolePunchBinding* B = Binding.Get())
		{
			if (!B->IsContentReadyForLatest())
			{
				Done(FString());
				return;
			}
		}
		// The no-draw fallback reports content ready with no frame of it in the render target yet.
		if (!bContentDrawn)
		{
			Done(FString());
			return;
		}
		// Scene RT pixels (Slate widget screenshots crop wrong inside the
		// punch's constraint-canvas geometry). The toolbar is not in the RT —
		// which is fine because inline punches hide the toolbar entirely, so
		// inline freeze-frames are pixel-identical to the punch; maximized
		// punches only freeze under popups, where the popup covers the swap.
		if (!Viewport)
		{
			Done(FString());
			return;
		}
		// Off the game thread (ReadPixels flushed rendering, a hitch every time the web refreshed the still). The
		// viewport is released through the render thread, after the commands this queues.
		FViewport* Target = Viewport;
		FrameCapture.Request([Target]() -> FRHITexture* { return Target->GetShaderResourceTexture().GetReference(); }, MoveTemp(Done));
	}

	/** Navigation ended: hand keyboard focus back to the web browser. The
	 *  inner SViewport keeps Slate focus after a drag, and focused-widget key
	 *  routing consumes keys before the outer widget's forwarding runs — so
	 *  spacebar-maximize died after the first camera interaction. Defined
	 *  out-of-line (needs the widget's complete type). */
	virtual void TrackingStopped() override;

	/** Orbit the camera around Bounds, Multiplier radii away (at least 100 units),
	 *  from the front (PunchFraming::FrontView) or from where it looks now, farther
	 *  in a view that sees less than its FOV one way (PunchFraming::ViewFit). That
	 *  framing is kept, so a view that changes shape before the user moves the camera
	 *  (an inline punch maximized) frames it again (RefitOnResize). */
	void FrameBounds(const FBoxSphereBounds& Bounds, float Multiplier, bool bFromFront)
	{
		// The view below is a plain one, as FocusViewportOnBox sets it.
		ToggleOrbitCamera(false);
		if (bFromFront)
		{
			SetViewRotation(PunchFraming::FrontView);
		}
		const FIntPoint Size = Viewport ? Viewport->GetSizeXY() : FIntPoint::ZeroValue;
		const float Fit = PunchFraming::ViewFit(Size, AspectRatio);
		SetLookAtLocation(Bounds.Origin);
		SetViewLocationForOrbiting(Bounds.Origin, PunchFraming::OrbitDistance(Bounds, Multiplier, Fit));
		Framing = FFraming{ Bounds, Multiplier, Fit, GetViewLocation(), GetViewRotation() };
		StandInPlacement.Reset();
	}

	/** The punch's own framing, or the page's stand-in camera, still stands (the
	 *  camera is where FrameBounds or PlaceStandInCamera put it) and the view changed
	 *  shape: place it again. Any camera move (a drag, the wheel, F, a remembered or
	 *  linked camera) ends it. */
	void RefitOnResize()
	{
		const FIntPoint Size = Viewport ? Viewport->GetSizeXY() : FIntPoint::ZeroValue;
		const float Fit = PunchFraming::ViewFit(Size, AspectRatio);
		if (StandInPlacement)
		{
			if (!PlainViewLocation().Equals(StandInPlacement->PlacedLocation, 0.01) || !PlainViewRotation().Equals(StandInPlacement->PlacedRotation, 0.01f)
				|| !GetLookAtLocation().Equals(StandInPlacement->PlacedLookAt, 0.01))
			{
				StandInPlacement.Reset();
			}
			else if (!FMath::IsNearlyEqual(Fit, StandInPlacement->Fit, 0.01f))
			{
				const FStandInPlacement Was = *StandInPlacement;
				PlaceStandInCamera(Was.Location, Was.LookAt);
			}
		}
		if (!Framing)
		{
			return;
		}
		if (!PlainViewLocation().Equals(Framing->Location, 0.01) || !PlainViewRotation().Equals(Framing->Rotation, 0.01f))
		{
			Framing.Reset();
			return;
		}
		if (!FMath::IsNearlyEqual(Fit, Framing->Fit, 0.01f))
		{
			const FFraming Was = *Framing;
			FrameBounds(Was.Bounds, Was.Multiplier, /*bFromFront*/ false);
		}
	}

	/** What the punch is showing, as FrameBounds frames it: its bounds and how many radii away. */
	void GetContentFraming(FBoxSphereBounds& OutBounds, float& OutMultiplier) const
	{
		OutBounds = FBoxSphereBounds(FVector::ZeroVector, FVector(50.0), 50.0);
		OutMultiplier = 2.3f;
		if (const IUnrealCanvasPunchContentHandler* Showing = ShowingHandler())
		{
			OutBounds = Showing->GetVisibleBounds();
			OutMultiplier = Showing->GetFramingDistanceMultiplier();
		}
		else if (MeshComponent && MeshComponent->IsVisible())
		{
			OutBounds = MeshComponent->Bounds;
		}
	}

	/** Reframe the camera on whatever the punch is showing (F / Focus
	 *  Selected) — the escape hatch for flying off into the void. */
	void FocusOnContent()
	{
		FBoxSphereBounds Bounds;
		float Multiplier = 0.0f;
		GetContentFraming(Bounds, Multiplier);
		FrameBounds(Bounds, Multiplier, /*bFromFront*/ false);
	}

	/** The page's own view stood in for this content (a card's while it converted, the maximized view's until it was
	 *  cached, either while the punch was elsewhere): the view goes on from where that one is, over the content's
	 *  framing and a remembered camera, and keeps up with it until the content's first frame shows. Its camera is in
	 *  units of the first framing's distance from the content's center
	 *  (FUnrealCanvasHolePunchRect::StandInCameraLocation), which here is FrameBounds' from the front. */
	void AdoptStandInCamera()
	{
		const UUnrealCanvasHolePunchBinding* B = OwnedBinding();
		if (!B)
		{
			return;
		}
		const FUnrealCanvasHolePunchRect Latest = B->GetLatest();
		if (!Latest.bHasStandInCamera || UUnrealCanvasHolePunchBinding::MakeSignature(Latest) != CurrentSig)
		{
			return;
		}
		// In framing distances: a camera this far out sees no content.
		constexpr double MaxStandInUnits = 1000.0;
		if (Latest.StandInCameraLocation.GetAbsMax() > MaxStandInUnits || Latest.StandInCameraLookAt.GetAbsMax() > MaxStandInUnits)
		{
			return;
		}
		PlaceStandInCamera(Latest.StandInCameraLocation, Latest.StandInCameraLookAt);
	}

	/** Places a camera given in framing units (AdoptStandInCamera) for this view's fit, and keeps the placement for
	 *  RefitOnResize. */
	void PlaceStandInCamera(const FVector& InLocation, const FVector& InLookAt)
	{
		FBoxSphereBounds Bounds;
		float Multiplier = 0.0f;
		GetContentFraming(Bounds, Multiplier);
		const FIntPoint Size = Viewport ? Viewport->GetSizeXY() : FIntPoint::ZeroValue;
		const float Fit = PunchFraming::ViewFit(Size, AspectRatio);
		const double Distance = PunchFraming::OrbitDistance(Bounds, Multiplier, Fit);
		const FVector Location = Bounds.Origin + InLocation * Distance;
		const FVector LookAt = Bounds.Origin + InLookAt * Distance;
		// A camera on its own pivot faces nowhere. AimPivotAheadInOrbit keeps a near pivot at least MinPivotDistance away.
		if (Location.Equals(LookAt))
		{
			return;
		}
		// A plain view, as a saved camera is applied.
		ToggleOrbitCamera(false);
		SetViewLocation(Location);
		SetViewRotation((LookAt - Location).Rotation());
		SetLookAtLocation(LookAt);
		AimPivotAheadInOrbit();
		StandInPlacement = FStandInPlacement{ InLocation, InLookAt, Fit, GetViewLocation(), GetViewRotation(), GetLookAtLocation() };
		// The content's own framing no longer stands, even where this camera happens to sit at its place.
		Framing.Reset();
	}

	/** F = refocus, ALWAYS. The flight camera binds F to "move down in local
	 *  space" and absorbs every key while a mouse button is held, so without
	 *  this intercept F could never reach the FocusViewportToSelection command
	 *  mid-navigation — it just descended. Local-down stays available on Q
	 *  (world down); refocus is worth more than a duplicate down key. */
	virtual bool InputKey(const FInputKeyEventArgs& EventArgs) override
	{
		if (EventArgs.Key == EKeys::F && EventArgs.Event == IE_Pressed)
		{
			FocusOnContent();
			return true;
		}
		return FEditorViewportClient::InputKey(EventArgs);
	}

	/** Lit content (mesh punches) shows the Lighting/Triangles toolbar block;
	 *  splats are self-lit so the key light and wireframe mean nothing there. */
	bool HasLitContent() const
	{
		const IUnrealCanvasPunchContentHandler* Showing = ShowingHandler();
		return Showing != nullptr && !Showing->WantsSplatEnvironment();
	}

	void ToggleMeshEdges()
	{
		bMeshEdges = !bMeshEdges;
		// Lit + MeshEdges is the engine's own "Lit Wireframe" recipe (the view
		// mode was deprecated in favor of exactly this flag); ShowFlags.cpp
		// drops TemporalAA automatically while it's on so the lines don't swim.
		EngineShowFlags.SetMeshEdges(bMeshEdges || bViewMeshEdges);
		Invalidate();
	}

	bool IsShowingMeshEdges() const { return bMeshEdges; }


private:
	/** Failure for the CURRENT signature, until a new attempt at it
	 *  (ResetContentReady): the maximized punch arm unmounts (see UnrealCanvasPanel's
	 *  bShow) so the web surface beneath gets its input back. */
	void MarkContentFailed()
	{
		if (UUnrealCanvasHolePunchBinding* B = OwnedBinding())
		{
			B->SetContentFailedSignature(CurrentSig);
		}
		else if (UUnrealCanvasHolePunchBinding* EB = ExtraBinding())
		{
			EB->SetSlotContentState(Slot, ClientId, CurrentSig, false);
		}
	}

	/** The current signature's content is applied: the binding's content-ready
	 *  channel, which the curtain and punch visibility gate on, says so once a
	 *  frame of it is drawn (PublishContentReady). Also the single restore
	 *  point for per-content camera memory: every content-becomes-ready site
	 *  passes through here AFTER its default framing, so a remembered camera
	 *  (the user's own, saved when they navigated away) wins over it. */
	void MarkContentReady()
	{
		bAdoptLinkedCamera = true;
		PendingReadySig = CurrentSig;
		PendingReadySinceSeconds = FPlatformTime::Seconds();
		bContentDrawn = false;
		// The content may land while the punch is hidden, and with the app in the background realtime is off.
		Invalidate();
		if (const FSavedCamera* Cam = SavedCameras.Find(CurrentSig))
		{
			// A saved camera is a plain view, also when content lands during an orbit drag.
			ToggleOrbitCamera(false);
			SetViewLocation(Cam->Location);
			SetViewRotation(Cam->Rotation);
			SetLookAtLocation(Cam->LookAt);
			AimPivotAheadInOrbit();
		}
		AdoptStandInCamera();
	}

	/** The pending content's first frame is drawn, or it waited too long: mark the binding's content-ready
	 *  channel. Content that newer content replaced is dropped instead: not every signature change goes through
	 *  ResetContentReady (an unknown view kind is marked failed). */
	void PublishContentReady()
	{
		const bool bSuperseded = PendingReadySig != CurrentSig;
		PendingReadySig.Reset();
		if (bSuperseded)
		{
			return;
		}
		if (UUnrealCanvasHolePunchBinding* B = OwnedBinding())
		{
			B->SetContentReadySignature(CurrentSig);
		}
		else if (UUnrealCanvasHolePunchBinding* EB = ExtraBinding())
		{
			EB->SetSlotContentState(Slot, ClientId, CurrentSig, true);
		}
		// It shows from now on, so what streams in over its first frames (Nanite pages, a splat's GPU data) keeps
		// drawing after the reveal too.
		NewContentDrawUntilSeconds = FPlatformTime::Seconds() + NewContentDrawSeconds;
	}

	/** The page keeps the camera of the still it shows for this content, and
	 *  that wins over the session's memory: the view must start where the still
	 *  is, which is also the camera a locked still was taken from. Restored by
	 *  MarkContentReady with the session's cameras. */
	void AdoptPageCamera(const FUnrealCanvasHolePunchRect& Rect)
	{
		if (Rect.bHasCamera && !CurrentSig.IsEmpty())
		{
			SavedCameras.Add(CurrentSig,
				{ Rect.CameraLocation, Rect.CameraRotation, Rect.CameraLookAt, FPlatformTime::Seconds() });
		}
	}

	/** Save the camera under the CURRENT signature before switching content,
	 *  so returning to it restores the user's framing instead of the default.
	 *  Session-local by design (dies with the punch widget); the page's own
	 *  copy (AdoptPageCamera) carries it across sessions. */
	void RememberCamera()
	{
		if (CurrentSig.IsEmpty())
		{
			return;
		}
		SavedCameras.Add(CurrentSig,
			{ PlainViewLocation(), PlainViewRotation(), GetLookAtLocation(), FPlatformTime::Seconds() });
		// Session-local map, but a long session browsing hundreds of results
		// must not grow it forever: evict the LEAST-RECENTLY-SAVED entry over
		// the cap. Revisited content re-saves on leave, so hot entries renew.
		constexpr int32 MaxSavedCameras = 128;
		if (SavedCameras.Num() > MaxSavedCameras)
		{
			FString OldestKey;
			double OldestAt = TNumericLimits<double>::Max();
			for (const TPair<FString, FSavedCamera>& Pair : SavedCameras)
			{
				if (Pair.Value.SavedAt < OldestAt)
				{
					OldestAt = Pair.Value.SavedAt;
					OldestKey = Pair.Key;
				}
			}
			SavedCameras.Remove(OldestKey);
		}
	}

	/** Async completion from the conversion cache. Applies the asset only if
	 *  the punch still targets the artifact the conversion was for. Routed by
	 *  the loaded asset's class, not the request kind — the mesh recipe can
	 *  legitimately produce either a static or a skeletal mesh. */
	void HandleCacheEntryReady(const FString& Key, bool bSuccess, const FSoftObjectPath& Primary)
	{
		if (Key != PendingKey)
		{
			return;
		}
		PendingKey.Reset();
		if (PendingSig != CurrentSig)
		{
			return; // target moved on while converting
		}
		// An extra surface that turned into a video while this client was hidden
		// (so it never ticked to notice): the media tier owns its slot now.
		FUnrealCanvasHolePunchRect Surface;
		const UUnrealCanvasHolePunchBinding* EB = ExtraBinding();
		if (Slot >= 2 && EB && EB->GetSurfaceInSlot(Slot, Surface) && FUnrealCanvasPunchMediaKinds::Contains(Surface.View))
		{
			return;
		}
		if (!bSuccess)
		{
			// Punch never reveals for this signature; the failure detail is in
			// LogUnrealCanvasAssetCache. Graph punches keep the thumbnail; the
			// maximized arm unmounts so the web surface stays interactive.
			MarkContentFailed();
			return;
		}
		UObject* Asset = Primary.TryLoad();
		UUnrealCanvasAssetConversionCache* Cache = GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
		TArray<UObject*> Parts;
		const bool bPartsLoaded = !Cache || LoadEntryParts(*Cache, Key, Parts);
		if (Asset && bPartsLoaded && ApplyAssetViaHandlers(Asset, Parts))
		{
			MarkContentReady();
			return;
		}
		// Conversion reported success but the result can't display here (bad
		// package, or a conversion kind without a matching display handler —
		// the two registries are separate registrations). Every signature must
		// terminate in ready OR failed, or a maximized punch curtains forever.
		const bool bLoadFailed = !Asset || !bPartsLoaded;
		UE_LOGF(LogUnrealCanvasHolePunchView, Warning, "punch: converted %ls but cannot display it (%ls)",
			*Key, bLoadFailed ? TEXT("package failed to load") : TEXT("no display handler for class"));
		// A package that does not load leaves the entry broken, as on a cache hit: drop it, so the next
		// view converts again. This signature stays failed, so nothing loops.
		FString Hash;
		FString Recipe;
		if (bLoadFailed && Cache && Key.Split(TEXT("_"), &Hash, &Recipe))
		{
			Cache->NotifyLoadFailed(Hash, Recipe);
		}
		MarkContentFailed();
	}

	/** The router (Topic 2): first handler whose CanApply accepts the asset
	 *  class shows it; every other handler hides — cross-kind visibility
	 *  leaks (the star-over-splat class of bug) are structurally impossible.
	 *  The placeholder stands down whenever real content applies. Parts are the
	 *  other meshes of the same import, drawn with it. */
	bool ApplyAssetViaHandlers(UObject* Asset, TConstArrayView<UObject*> Parts = {})
	{
		IUnrealCanvasPunchContentHandler* Chosen = nullptr;
		for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& H : Handlers)
		{
			if (!Chosen && H->CanApply(Asset))
			{
				Chosen = H.Get();
			}
		}
		if (!Chosen)
		{
			UE_LOGF(LogUnrealCanvasHolePunchView, Warning, "No punch handler for asset class %ls",
				Asset ? *Asset->GetClass()->GetName() : TEXT("null"));
			return false;
		}
		for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& H : Handlers)
		{
			if (H.Get() != Chosen)
			{
				H->Hide();
			}
		}
		if (MeshComponent)
		{
			MeshComponent->SetVisibility(false);
		}
		Chosen->SetRecentered(bWantRecenter);
		if (Chosen->SupportsSkeletonControls())
		{
			Chosen->SetShowMesh(bShowMesh);
		}
		Chosen->ApplyParts(Asset, Parts);
		if (Chosen->SupportsSkeletonControls())
		{
			// New content = new material slots; re-assert the ghost override.
			ApplyGhostOpacity();
			// Warm the ghost material now: its shaders compile async while the
			// user is still looking at the fully-opaque mesh, instead of
			// hitching the first opacity drag of the session.
			GetUnrealCanvasPunchGhostMaterial();
		}
		SetSplatEnvironment(Chosen->WantsSplatEnvironment());
		UE_LOGF(LogUnrealCanvasHolePunchView, Log, "punch: applied %ls (%ls)",
			*Asset->GetName(), *Asset->GetClass()->GetName());

		// New mesh content is framed from the front, not from whatever side the
		// last content was left at. A camera remembered for this content still
		// wins (MarkContentReady). A splat environment keeps the rotation it finds.
		FrameBounds(Chosen->GetVisibleBounds(), Chosen->GetFramingDistanceMultiplier(), /*bFromFront*/ !Chosen->WantsSplatEnvironment());

		// While the app is in the background the editor turns realtime off for every viewport, which then
		// draws only when asked. New content must still show there (a run landing in the selected node, a
		// switch made from another window), with what streams in over its first frames: Nanite pages, a
		// splat's GPU data. Tick keeps it drawing for a moment.
		NewContentDrawUntilSeconds = FPlatformTime::Seconds() + NewContentDrawSeconds;
		return true;
	}

	/** First handler currently displaying content (convergence, F-framing). */
	IUnrealCanvasPunchContentHandler* ShowingHandler() const
	{
		for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& H : Handlers)
		{
			if (H->IsShowing())
			{
				return H.Get();
			}
		}
		return nullptr;
	}

	/** The showing handler that opted into skeleton controls, if any. */
	IUnrealCanvasPunchContentHandler* SkeletonControlsHandler() const
	{
		for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& H : Handlers)
		{
			if (H->SupportsSkeletonControls() && H->IsShowing())
			{
				return H.Get();
			}
		}
		return nullptr;
	}

	/** Restore the placeholder (CVar shader ball) presentation: cached mesh
	 *  and splat hidden, placeholder static mesh visible. */
	void ShowPlaceholderMesh()
	{
		for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& H : Handlers)
		{
			H->Hide();
		}
		if (MeshComponent)
		{
			if (!MeshComponent->IsVisible())
			{
				MeshComponent->SetVisibility(true);
			}
			// Re-apply the CVar mesh if the cached-mesh path repurposed the
			// component (AppliedMeshPath was reset on apply).
			const FString Path = CVarUnrealCanvasHolePunchMeshPath.GetValueOnGameThread();
			if (Path != AppliedMeshPath)
			{
				ApplyMeshPath(Path);
			}
		}
	}

	/** Toggle the splat presentation: floor and HDRI environment off (splats
	 *  are self-lit; the floor slices subjects placed at/below origin). Meshes
	 *  get the floor back (FUnrealCanvasPunchPreviewScene::SetFloor). */
	void SetSplatEnvironment(bool bSplat)
	{
		if (bSplatEnvironment == bSplat || !AdvScene)
		{
			return;
		}
		bSplatEnvironment = bSplat;
		ApplyFloorVisibility();
		ApplyEnvironmentVisibility();
	}

	void ApplyFloorVisibility()
	{
		if (AdvScene)
		{
			AdvScene->SetFloor(PageLight, bSplatEnvironment);
		}
	}

	/** The HDRI backdrop sphere is permanently hidden — content sits in the
	 *  neutral grey void while keeping the profile's image-based lighting. */
	void ApplyEnvironmentVisibility()
	{
		if (AdvScene)
		{
			AdvScene->SetEnvironmentVisibility(false, /*bDirect*/ true);
		}
	}

	/** Push the CVar speed into the continuous camera-speed settings (the
	 *  system WASD flight actually reads in 5.7+). */
	void ApplyCameraSpeed()
	{
		const float Speed = FMath::Clamp(CVarUnrealCanvasHolePunchCameraSpeedScale.GetValueOnGameThread(), 0.0001f, 100.0f);
		FEditorViewportCameraSpeedSettings Settings = GetCameraSpeedSettings();
		Settings.SetCurrentSpeed(Speed);
		SetCameraSpeedSettings(Settings);
		LastAppliedSpeed = CVarUnrealCanvasHolePunchCameraSpeedScale.GetValueOnGameThread();
	}

	TWeakObjectPtr<UUnrealCanvasHolePunchBinding> Binding;
	const int32 Slot; // 0 = the punch's viewport, 1 = a mesh wipe's B side, 2+ = an extra surface
	FString CurrentLink; // link key of the surface shown ("" = its own camera)
	uint64 AppliedLinkSeq = 0;
	/** This client in the link cameras: unique for the session, where an
	 *  address could be reused by a later client. */
	const uint64 ClientId = NextClientId();
	static uint64 NextClientId()
	{
		static uint64 Last = 0;
		return ++Last;
	}
	bool bAdoptLinkedCamera = false;
	FVector LastLinkedLocation = FVector::ZeroVector;
	FRotator LastLinkedRotation = FRotator::ZeroRotator;
	FVector LastLinkedLookAt = FVector::ZeroVector;
	float LastLinkedFOV = 0.0f;
	FUnrealCanvasPunchPreviewScene* AdvScene = nullptr; // owned by the widget, outlives the client

	/** The freeze-frame, read back off the game thread (FUnrealCanvasPunchFrameCapture). */
	FUnrealCanvasPunchFrameCapture FrameCapture;
	bool bSplatEnvironment = false;
	/** How long new content keeps the viewport drawing when it is not realtime, and until when. */
	static constexpr double NewContentDrawSeconds = 1.0;
	double NewContentDrawUntilSeconds = 0.0;
	/** The signature whose content is applied and waits for its first frame (MarkContentReady), and since when. */
	FString PendingReadySig;
	double PendingReadySinceSeconds = 0.0;
	/** How long applied content waits for a frame before it is reported ready anyway. */
	static constexpr double FirstDrawWaitSeconds = 0.5;
	/** A frame of the current content is in the render target, which CaptureFrame reads. */
	bool bContentDrawn = false;
	/** The nearest an Orbit pivot is put ahead of the camera, in world units. */
	static constexpr double MinPivotDistance = 1.0;
	UStaticMeshComponent* MeshComponent = nullptr; // PLACEHOLDER ball only (content components are handler-owned)
	/** Display handlers, registry-built (Topic 2). Content components and
	 *  keep-alive references live inside them. */
	TArray<TSharedPtr<IUnrealCanvasPunchContentHandler>> Handlers;
	bool bShowSkeleton = false; // bone overlay (toolbar toggle)
	bool bShowMesh = true; // skeletal surface draw (toolbar toggle; off = bones only)
	bool LastCVarShowSkeleton = false; // change-detect for the console mirror
	bool LastCVarShowMesh = true;
	float LastAppliedFOV = -1.0f;
	bool bMeshEdges = false; // triangles overlay (toolbar toggle; lit + MeshEdges)
	FString AppliedMeshView; // the web's map view the render reflects ("" = lit)
	FString AppliedNav; // the node's camera mode the navigation follows ("" = fly)
	bool bViewMeshEdges = false; // the map view draws edges (OR'd with the toolbar toggle)
	bool bViewUVChecker = false; // the map view draws the UV checker in every slot
	TStrongObjectPtr<UMaterialInterface> UVCheckerMaterial; // created on first use
	/** The punch's last fitted framing (FrameBounds) while the camera stays where it put it: what to frame again
	 *  if the view changes shape (RefitOnResize), the fit it used, and the camera it set. */
	struct FFraming
	{
		FBoxSphereBounds Bounds;
		float Multiplier = 2.3f;
		float Fit = 1.0f;
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
	};
	TOptional<FFraming> Framing;
	/** The page's stand-in camera as PlaceStandInCamera placed it, while the camera stays there: placed again for a
	 *  view that changes shape (RefitOnResize), as a viewport hidden meanwhile keeps the size it last showed. */
	struct FStandInPlacement
	{
		FVector Location = FVector::ZeroVector; // in framing units (FUnrealCanvasHolePunchRect::StandInCameraLocation)
		FVector LookAt = FVector::ZeroVector;
		float Fit = 1.0f;
		FVector PlacedLocation = FVector::ZeroVector;
		FRotator PlacedRotation = FRotator::ZeroRotator;
		FVector PlacedLookAt = FVector::ZeroVector;
	};
	TOptional<FStandInPlacement> StandInPlacement;
	/** Orbit took over from Fly during a drag, which keeps the view in orbit form: AimPivotAtContentDepth once it ends. */
	bool bAimPivotAfterDrag = false;
	/** The page's light as last applied (ApplyPageLight): while it sends one, its Lighting controls set the light and
	 *  the floor (a splat's view hides it anyway, SetSplatEnvironment). */
	TOptional<FUnrealCanvasPunchLight> PageLight;
	float GhostOpacity = 1.0f; // skeletal surface opacity (1 = original materials)
	TStrongObjectPtr<UMaterialInstanceDynamic> GhostMID; // shared across slots
	bool bWantRecenter = false; // latest web "Center mesh at ground" preference
	bool bAppliedRecenter = false; // what the component transform currently reflects
	FString AppliedMeshPath;
	float MeshPollAccum = 0.0f;
	float LastAppliedSpeed = -1.0f;
	float NonSplatViewSeconds = 1.0f; // start past the debounce: initial state is mesh mode

	/** Per-content camera memory (see RememberCamera / MarkContentReady). */
	struct FSavedCamera
	{
		FVector Location;
		FRotator Rotation;
		FVector LookAt;
		double SavedAt = 0.0; // FPlatformTime::Seconds(), for LRU eviction
	};
	TMap<FString, FSavedCamera> SavedCameras;

	// Cache-resolution state: the punch signature currently applied/awaited.
	FString CurrentSig;
	FString LastHealedSig; // one convergence-heal attempt per signature
	FString PendingKey; // cache key of the in-flight conversion we subscribed to
	FString PendingSig; // punch signature that conversion was requested for
	FDelegateHandle EntryReadyHandle;
	FDelegateHandle ContentChangedHandle;
	FDelegateHandle LightChangedHandle;
	FDelegateHandle FocusRequestedHandle;
};

/** Navigating = any mouse button held. WASD flight (RMB), orbit (LMB/Alt),
 *  and dolly all hold a button; a bare keystroke while merely hovering is
 *  web business. */

FReply SUnrealCanvasHolePunchViewport::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	// "Navigating" = THIS viewport is mouse-tracking (orbit/fly drag), not
	// merely "some Slate button is pressed" — a drag that started on the web
	// (node drag, slider) must not reroute keys away from the browser while
	// the cursor happens to pass over the punch.
	if (!(Client.IsValid() && Client->IsTracking()))
	{
		if (const TSharedPtr<SWidget> Target = KeyForwardTarget.Pin())
		{
			return Target->OnKeyDown(Target->GetCachedGeometry(), InKeyEvent);
		}
		return FReply::Unhandled();
	}
	return SEditorViewport::OnKeyDown(MyGeometry, InKeyEvent);
}

FReply SUnrealCanvasHolePunchViewport::OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (!(Client.IsValid() && Client->IsTracking()))
	{
		if (const TSharedPtr<SWidget> Target = KeyForwardTarget.Pin())
		{
			return Target->OnKeyUp(Target->GetCachedGeometry(), InKeyEvent);
		}
		return FReply::Unhandled();
	}
	return SEditorViewport::OnKeyUp(MyGeometry, InKeyEvent);
}

FReply SUnrealCanvasHolePunchViewport::OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& InCharacterEvent)
{
	if (!(Client.IsValid() && Client->IsTracking()))
	{
		if (const TSharedPtr<SWidget> Target = KeyForwardTarget.Pin())
		{
			return Target->OnKeyChar(Target->GetCachedGeometry(), InCharacterEvent);
		}
		return FReply::Unhandled();
	}
	return SEditorViewport::OnKeyChar(MyGeometry, InCharacterEvent);
}

void SUnrealCanvasHolePunchViewport::Construct(const FArguments& InArgs)
{
	Binding = InArgs._Binding;
	KeyForwardTarget = InArgs._KeyForwardTarget;
	Slot = InArgs._Slot;
	LiveBySlot.Add(Slot, SharedThis(this));
	// FAdvancedPreviewScene reads the same UAssetViewerSettings profile the
	// static-mesh editor uses (HDRI environment, lighting, floor), so the
	// preview here is lighting-comparable with the asset editor's.
	PreviewScene = MakeShared<FUnrealCanvasPunchPreviewScene>();
	SEditorViewport::Construct(SEditorViewport::FArguments());
}

FMargin SUnrealCanvasHolePunchViewport::GetRenderInsets() const
{
	if (!ViewportWidget.IsValid())
	{
		return FMargin(0.0f);
	}
	const FGeometry& Outer = GetCachedGeometry();
	const FGeometry& Inner = ViewportWidget->GetCachedGeometry();
	const FVector2D TopLeft = FVector2D(Outer.AbsoluteToLocal(Inner.GetAbsolutePosition()));
	const FVector2D BottomRight = FVector2D(Outer.AbsoluteToLocal(Inner.GetAbsolutePosition() + Inner.GetAbsoluteSize()));
	const FVector2D Size = FVector2D(Outer.GetLocalSize());
	return FMargin(
		FMath::Max(0.0, TopLeft.X), FMath::Max(0.0, TopLeft.Y),
		FMath::Max(0.0, Size.X - BottomRight.X), FMath::Max(0.0, Size.Y - BottomRight.Y));
}

bool SUnrealCanvasHolePunchViewport::IsVisible() const
{
	return SEditorViewport::IsVisible() || (Client.IsValid() && Client->IsFirstDrawPending());
}

void SUnrealCanvasHolePunchViewport::OnFocusViewportToSelection()
{
	if (Client.IsValid())
	{
		Client->FocusOnContent();
	}
}

SUnrealCanvasHolePunchViewport::~SUnrealCanvasHolePunchViewport()
{
	// Only its own entry: a newer viewport may hold the slot by now.
	const TWeakPtr<SUnrealCanvasHolePunchViewport>* Entry = LiveBySlot.Find(Slot);
	if (Entry && (!Entry->IsValid() || Entry->HasSameObject(this)))
	{
		LiveBySlot.Remove(Slot);
	}
	// The client caches a raw FPreviewScene*; drop it before the scene dies.
	Client.Reset();
}

TSharedPtr<SWidget> SUnrealCanvasHolePunchViewport::BuildViewportToolbar()
{
	// A wipe's B side is painted right of the divider only, under slot 0's toolbar.
	if (Slot != 0)
	{
		return nullptr;
	}
	// Same shape as SNiagaraGaussianSplatViewport: a slim right-aligned
	// toolbar with the standard Camera submenu (camera speed lives there),
	// view modes, and the preview-scene profile menu.
	const FName ViewportToolbarName = "UnrealCanvasHolePunch.ViewportToolbar";
	if (!UToolMenus::Get()->IsMenuRegistered(ViewportToolbarName))
	{
		UToolMenu* const Menu = UToolMenus::Get()->RegisterMenu(ViewportToolbarName, NAME_None, EMultiBoxType::SlimHorizontalToolBar);
		Menu->StyleName = "ViewportToolbar";

		FToolMenuSection& RightSection = Menu->AddSection("Right");
		RightSection.Alignment = EToolMenuSectionAlign::Last;
		// Deliberately minimal: the engine's own camera-speed slider widget in
		// a bare submenu. NOT stock CreateCameraSpeedMenu(), which also brings
		// a numeric button label whose decimal count changes across 1.0 (the
		// button jitters) and a raised "Reset Camera Speed" low-speed warning —
		// both unwanted here. Camera view types and view modes read poorly on
		// splats today (only Lit shows anything), so they stay out until they
		// earn a place. Preview-scene profile stays for tuning mesh lighting.
		RightSection.AddEntry(FToolMenuEntry::InitSubMenu(
			"CameraSpeed",
			NSLOCTEXT("UnrealCanvasHolePunch", "CameraSpeedSubMenu", "Camera Speed"),
			UE::UnrealEd::GetCameraSpeedTooltip(),
			FNewToolMenuDelegate::CreateLambda(
				[](UToolMenu* InMenu)
				{
					FToolMenuSection& Section = InMenu->AddSection(
						"CameraSpeed", NSLOCTEXT("UnrealCanvasHolePunch", "CameraSpeedLabel", "Camera Speed"));
					if (UUnrealEdViewportToolbarContext* const Context = InMenu->FindContext<UUnrealEdViewportToolbarContext>())
					{
						Section.AddEntry(FToolMenuEntry::InitWidget(
							"CameraSpeedWidget",
							UE::UnrealEd::CreateCameraSpeedWidget(Context->Viewport),
							FText::GetEmpty()));
					}
				}),
			false,
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "ViewportToolbar.CameraSpeed")));
		{
			const FName AssetViewerProfileMenuName = "UnrealCanvasHolePunch.ViewportToolbar.AssetViewerProfile";
			RightSection.AddEntry(UE::UnrealEd::CreateAssetViewerProfileSubmenu());
			UE::AdvancedPreviewScene::Menus::ExtendAdvancedPreviewSceneSettings(AssetViewerProfileMenuName);
		}
	}

	// Skeleton controls live in their OWN toolbar block so the whole thing can
	// collapse when the content isn't skeletal — a visible-but-disabled
	// Skeleton menu reads as "this is a skeletal mesh" on static content.
	// (Registered menus are shared across punch instances, so per-content
	// visibility can't live on the entry; it lives on the generated widget.)
	const FName SkeletonToolbarName = "UnrealCanvasHolePunch.ViewportToolbarSkeleton";
	if (!UToolMenus::Get()->IsMenuRegistered(SkeletonToolbarName))
	{
		UToolMenu* const Menu = UToolMenus::Get()->RegisterMenu(SkeletonToolbarName, NAME_None, EMultiBoxType::SlimHorizontalToolBar);
		Menu->StyleName = "ViewportToolbar";
		FToolMenuSection& Section = Menu->AddSection("Skeleton");
		Section.AddEntry(FToolMenuEntry::InitSubMenu(
			"Skeleton",
			NSLOCTEXT("UnrealCanvasHolePunch", "SkeletonSubMenu", "Skeleton"),
			NSLOCTEXT("UnrealCanvasHolePunch", "SkeletonSubMenuTooltip", "Bone visualization for skeletal meshes"),
			FNewToolMenuDelegate::CreateLambda(
				[](UToolMenu* InMenu)
				{
					UUnrealEdViewportToolbarContext* const Context = InMenu->FindContext<UUnrealEdViewportToolbarContext>();
					const TSharedPtr<SEditorViewport> ViewportWidget = Context ? Context->Viewport.Pin() : nullptr;
					if (!ViewportWidget.IsValid())
					{
						return;
					}
					// This menu only ever mounts on SUnrealCanvasHolePunchViewport.
					const TWeakPtr<FUnrealCanvasHolePunchViewportClient> WeakClient =
						static_cast<SUnrealCanvasHolePunchViewport*>(ViewportWidget.Get())->GetPunchClient();

					FToolMenuSection& Section = InMenu->AddSection(
						"Skeleton", NSLOCTEXT("UnrealCanvasHolePunch", "SkeletonLabel", "Skeleton"));
					Section.AddMenuEntry(
						"ShowSkeleton",
						NSLOCTEXT("UnrealCanvasHolePunch", "ShowSkeleton", "Skeleton"),
						NSLOCTEXT("UnrealCanvasHolePunch", "ShowSkeletonTooltip", "Draw the bones over the mesh (they show through the surface)"),
						FSlateIcon(),
						FUIAction(
							FExecuteAction::CreateLambda([WeakClient]
							{
								if (const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin()) { C->ToggleShowSkeleton(); }
							}),
							FCanExecuteAction::CreateLambda([WeakClient]
							{
								const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin();
								return C.IsValid() && C->HasSkeletalContent();
							}),
							FIsActionChecked::CreateLambda([WeakClient]
							{
								const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin();
								return C.IsValid() && C->IsShowingSkeleton();
							})),
						EUserInterfaceActionType::ToggleButton);
					Section.AddMenuEntry(
						"ShowMesh",
						NSLOCTEXT("UnrealCanvasHolePunch", "ShowMesh", "Mesh"),
						NSLOCTEXT("UnrealCanvasHolePunch", "ShowMeshTooltip", "Draw the mesh surface (off = bones only)"),
						FSlateIcon(),
						FUIAction(
							FExecuteAction::CreateLambda([WeakClient]
							{
								if (const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin()) { C->ToggleShowMesh(); }
							}),
							FCanExecuteAction::CreateLambda([WeakClient]
							{
								const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin();
								return C.IsValid() && C->HasSkeletalContent();
							}),
							FIsActionChecked::CreateLambda([WeakClient]
							{
								const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin();
								return C.IsValid() && C->IsShowingMesh();
							})),
						EUserInterfaceActionType::ToggleButton);
					// Surface opacity: ghost the mesh so the bone overlay reads
					// through it (parity with the web viewer's opacity slider).
					Section.AddEntry(FToolMenuEntry::InitWidget(
						"MeshOpacity",
						SNew(SBox).Padding(FMargin(8.0f, 2.0f)).MinDesiredWidth(160.0f)
						[
							SNew(SSpinBox<float>)
							.MinValue(0.05f).MaxValue(1.0f)
							.MinSliderValue(0.05f).MaxSliderValue(1.0f)
							.Delta(0.0f)
							.Value_Lambda([WeakClient]
							{
								const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin();
								return C.IsValid() ? C->GetGhostOpacity() : 1.0f;
							})
							.OnValueChanged_Lambda([WeakClient](float V)
							{
								if (const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin()) { C->SetGhostOpacity(V); }
							})
						],
						NSLOCTEXT("UnrealCanvasHolePunch", "MeshOpacity", "Opacity")));
				}),
			false,
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.SkeletalMesh")));
	}

	// Mesh display tools: triangles overlay + key-light controls. Own block so
	// it collapses for splats (self-lit; wireframe/lighting mean nothing there).
	const FName MeshToolbarName = "UnrealCanvasHolePunch.ViewportToolbarMesh";
	if (!UToolMenus::Get()->IsMenuRegistered(MeshToolbarName))
	{
		UToolMenu* const Menu = UToolMenus::Get()->RegisterMenu(MeshToolbarName, NAME_None, EMultiBoxType::SlimHorizontalToolBar);
		Menu->StyleName = "ViewportToolbar";
		FToolMenuSection& Section = Menu->AddSection("MeshDisplay");
		// Registered menus are SHARED across punch instances: resolve the
		// client from the per-generation context, never capture a widget.
		const auto ClientFromContext = [](const FToolMenuContext& Ctx) -> TSharedPtr<FUnrealCanvasHolePunchViewportClient>
		{
			const UUnrealEdViewportToolbarContext* const Context = Ctx.FindContext<UUnrealEdViewportToolbarContext>();
			const TSharedPtr<SEditorViewport> ViewportWidget = Context ? Context->Viewport.Pin() : nullptr;
			if (!ViewportWidget.IsValid())
			{
				return nullptr;
			}
			return static_cast<SUnrealCanvasHolePunchViewport*>(ViewportWidget.Get())->GetPunchClient();
		};
		FToolUIAction TrianglesAction;
		TrianglesAction.ExecuteAction = FToolMenuExecuteAction::CreateLambda(
			[ClientFromContext](const FToolMenuContext& Ctx)
			{
				if (const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = ClientFromContext(Ctx)) { C->ToggleMeshEdges(); }
			});
		TrianglesAction.GetActionCheckState = FToolMenuGetActionCheckState::CreateLambda(
			[ClientFromContext](const FToolMenuContext& Ctx)
			{
				const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = ClientFromContext(Ctx);
				return C.IsValid() && C->IsShowingMeshEdges() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			});
		Section.AddEntry(FToolMenuEntry::InitMenuEntry(
			"Triangles",
			NSLOCTEXT("UnrealCanvasHolePunch", "TrianglesToggle", "Triangles"),
			NSLOCTEXT("UnrealCanvasHolePunch", "TrianglesToggleTooltip", "Overlay the wireframe on the lit surface (topology / retopo check)"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "EditorViewport.WireframeMode"),
			FToolUIActionChoice(TrianglesAction),
			EUserInterfaceActionType::ToggleButton));
	}

	FToolMenuContext ViewportToolbarContext;
	ViewportToolbarContext.AppendCommandList(PreviewScene->GetCommandList());
	ViewportToolbarContext.AppendCommandList(GetCommandList());
	{
		UUnrealEdViewportToolbarContext* const ContextObject = NewObject<UUnrealEdViewportToolbarContext>();
		ContextObject->Viewport = SharedThis(this);
		ViewportToolbarContext.AddObject(ContextObject);
	}

	// Compose: [spacer][skeleton block (collapses without skeletal content)][base].
	// The visibility lambda re-evaluates per paint, so the block appears the
	// moment skeletal content lands and vanishes for static/splat content.
	// The WHOLE toolbar exists only for the maximized punch: at node size it
	// overflows into clutter, and hiding it keeps inline freeze-frames (scene
	// RT only) pixel-identical to the live punch.
	const TWeakPtr<FUnrealCanvasHolePunchViewportClient> WeakClient = Client;
	const TWeakObjectPtr<UUnrealCanvasHolePunchBinding> WeakBinding = Binding;
	// SBorder, not SBox: the slim-toolbar style is translucent, and the
	// freeze-frame underlay (a stale copy of the render) showed through the
	// row. An opaque panel background reads intentional over the render.
	return SNew(SBorder)
		.BorderImage(FAppStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.Padding(0.0f)
		.Visibility_Lambda([WeakBinding]()
		{
			const UUnrealCanvasHolePunchBinding* B = WeakBinding.Get();
			return B && B->GetLatest().bMaximized ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SSpacer)
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox)
			.Visibility_Lambda([WeakClient]()
			{
				const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin();
				return C.IsValid() && C->HasLitContent() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				UToolMenus::Get()->GenerateWidget(MeshToolbarName, ViewportToolbarContext)
			]
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox)
			.Visibility_Lambda([WeakClient]()
			{
				const TSharedPtr<FUnrealCanvasHolePunchViewportClient> C = WeakClient.Pin();
				return C.IsValid() && C->HasSkeletalContent() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				UToolMenus::Get()->GenerateWidget(SkeletonToolbarName, ViewportToolbarContext)
			]
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			UToolMenus::Get()->GenerateWidget(ViewportToolbarName, ViewportToolbarContext)
		]
		];
}

void FUnrealCanvasHolePunchViewportClient::TrackingStopped()
{
	FEditorViewportClient::TrackingStopped();
	if (const TSharedPtr<SEditorViewport> W = GetEditorViewportWidget())
	{
		if (const TSharedPtr<SWidget> Target = static_cast<SUnrealCanvasHolePunchViewport*>(W.Get())->GetKeyForwardTarget())
		{
			FSlateApplication::Get().SetKeyboardFocus(Target);
		}
	}
}

TSharedRef<FEditorViewportClient> SUnrealCanvasHolePunchViewport::MakeEditorViewportClient()
{
	Client = MakeShared<FUnrealCanvasHolePunchViewportClient>(PreviewScene.Get(), SharedThis(this), Binding, Slot);

	// Route JS capture() calls to this client's render. Weak both ways: the
	// binding outlives panel rebuilds, the client dies with the widget.
	// Slot 0 only: it is the picture the punch shows.
	UUnrealCanvasHolePunchBinding* B = Binding.Get();
	if (B && Slot == 0)
	{
		TWeakPtr<FUnrealCanvasHolePunchViewportClient> WeakClient = Client;
		B->SetCaptureHandler(FUnrealCanvasHolePunchCaptureHandler::CreateLambda([WeakClient]() -> FString
		{
			const TSharedPtr<FUnrealCanvasHolePunchViewportClient> Pinned = WeakClient.Pin();
			return Pinned.IsValid() ? Pinned->CaptureToFile() : FString();
		}));
		B->SetFrameHandler(FUnrealCanvasHolePunchFrameHandler::CreateLambda([WeakClient](TFunction<void(const FString&)> Done)
		{
			const TSharedPtr<FUnrealCanvasHolePunchViewportClient> Pinned = WeakClient.Pin();
			if (Pinned.IsValid())
			{
				Pinned->CaptureFrame(MoveTemp(Done));
			}
			else
			{
				Done(FString());
			}
		}));
	}
	return Client.ToSharedRef();
}
