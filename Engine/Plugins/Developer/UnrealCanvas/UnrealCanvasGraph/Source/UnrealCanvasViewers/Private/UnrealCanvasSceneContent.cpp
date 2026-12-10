// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSceneContent.h"

#include "AdvancedPreviewScene.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "UnrealCanvasViewersModule.h"
#include "SkeletalDebugRendering.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

// GaussianSplat plugin headers, included directly rather than resolved by short name: NanoGS declares
// a same-named component class, so a short-name lookup binds to whichever of the two the linker saw
// first -- which is a coin flip that changes with unrelated edits. UNREALCANVAS_HAS_GSPLAT is a directory
// probe in this module's Build.cs; the plugin exists in //Fortnite/Main and not in Partner-VP-5.8.
#if UNREALCANVAS_HAS_GSPLAT
#include "GaussianSplat.h"
#include "GaussianSplatComponent.h"
#endif

namespace
{
	/**
	 * XY centred on the origin, bounds bottom at Z=0.
	 *
	 * A *component* offset rather than a vertex rewrite, so a bone overlay and its mesh move together
	 * and nothing about the imported asset changes. Off restores the as-authored transform, which is
	 * what someone comparing against the source file wants.
	 */
	FVector RecenterOffset(bool bRecenter, const FBoxSphereBounds& Bounds)
	{
		return bRecenter
			? FVector(-Bounds.Origin.X, -Bounds.Origin.Y, -(Bounds.Origin.Z - Bounds.BoxExtent.Z))
			: FVector::ZeroVector;
	}

	/** What to frame when a handler has nothing to measure -- a metre-ish box at the origin, so the
	 *  camera lands somewhere sane rather than at the far plane. */
	FBoxSphereBounds FallbackBounds()
	{
		return FBoxSphereBounds(FVector::ZeroVector, FVector(50.0), 50.0);
	}

	/** One colour for every bone: nothing in this viewport selects a bone, so Persona's five-colour
	 *  scheme would be five names for the same state. Matches the web viewer's skeleton green. */
	const FLinearColor SkeletonColor(0.15f, 0.9f, 0.35f, 1.0f);

	class FUnrealCanvasStaticMeshContent final : public IUnrealCanvasSceneContent
	{
	public:
		explicit FUnrealCanvasStaticMeshContent(FAdvancedPreviewScene& InScene) : Scene(&InScene) {}

		virtual bool CanApply(UObject* Asset) const override { return Cast<UStaticMesh>(Asset) != nullptr; }

		virtual void Apply(UObject* Asset) override
		{
			UStaticMesh* Mesh = CastChecked<UStaticMesh>(Asset);

			// Taken before the component exists: until FPreviewScene::AddComponent roots it, nothing
			// else is holding this asset and a collection between here and there would take it.
			KeepAlive = TStrongObjectPtr<UObject>(Mesh);

			if (!Component)
			{
				Component = NewObject<UStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
				Scene->AddComponent(Component, FTransform::Identity);
			}

			Component->SetStaticMesh(Mesh);
			Component->SetVisibility(true);
			ApplyRecenter();
		}

		virtual void Hide() override
		{
			if (Component && Component->IsVisible())
			{
				Component->SetVisibility(false);
			}

			// Released so the conversion cache's LRU can evict the entry. The component stays, empty:
			// creating one per asset would leak a component per result the user scrolls past.
			KeepAlive.Reset();
		}

		virtual bool IsShowing() const override { return KeepAlive.IsValid() && Component && Component->IsVisible(); }

		virtual FBoxSphereBounds GetVisibleBounds() const override
		{
			return Component ? Component->Bounds : FallbackBounds();
		}

		virtual void SetRecentered(bool bInRecentered) override
		{
			bRecentered = bInRecentered;
			ApplyRecenter();
		}

	private:
		void ApplyRecenter()
		{
			if (Component && Component->GetStaticMesh())
			{
				Component->SetRelativeLocation(RecenterOffset(bRecentered, Component->GetStaticMesh()->GetBounds()));
			}
		}

		FAdvancedPreviewScene* Scene = nullptr;
		UStaticMeshComponent* Component = nullptr; // rooted by FPreviewScene once added
		TStrongObjectPtr<UObject> KeepAlive;
		bool bRecentered = false;
	};

	class FUnrealCanvasSkeletalMeshContent final : public IUnrealCanvasSceneContent
	{
	public:
		explicit FUnrealCanvasSkeletalMeshContent(FAdvancedPreviewScene& InScene) : Scene(&InScene) {}

		virtual bool CanApply(UObject* Asset) const override { return Cast<USkeletalMesh>(Asset) != nullptr; }

		virtual void Apply(UObject* Asset) override
		{
			USkeletalMesh* Mesh = CastChecked<USkeletalMesh>(Asset);
			KeepAlive = TStrongObjectPtr<UObject>(Mesh);

			if (!Component)
			{
				// Persona's own preview component rather than a plain USkeletalMeshComponent: it is what
				// exposes the evaluated bone transforms a skeleton overlay draws from, and it is what
				// every animated preview in the editor already uses -- so animation, LODs and morphs
				// behave the way the user expects from an asset editor.
				Component = NewObject<UDebugSkelMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
				Component->SetSkeletalMesh(Mesh);
				Scene->AddComponent(Component, FTransform::Identity);
			}
			else
			{
				Component->SetSkeletalMesh(Mesh);
			}

			// Visibility is the Mesh toggle, not liveness -- see IsShowing.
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

		/** Ownership rather than visibility, deliberately: with the surface toggled off the bones are
		 *  still being drawn, and a viewport that concluded "nothing is showing" would frame the void
		 *  and offer no skeleton controls -- on the one content class that has them. */
		virtual bool IsShowing() const override { return KeepAlive.IsValid() && Component != nullptr; }

		virtual FBoxSphereBounds GetVisibleBounds() const override
		{
			return Component ? Component->Bounds : FallbackBounds();
		}

		virtual void SetRecentered(bool bInRecentered) override
		{
			bRecentered = bInRecentered;
			ApplyRecenter();
		}

		virtual bool SupportsSkeletonControls() const override { return true; }

		virtual void SetShowSkeleton(bool bShow) override { bShowSkeleton = bShow; }
		virtual bool IsShowingSkeleton() const override { return bShowSkeleton; }

		virtual void SetShowMesh(bool bShow) override
		{
			bShowMesh = bShow;
			if (Component && KeepAlive.IsValid())
			{
				Component->SetVisibility(bShow);
			}
		}

		virtual bool IsShowingMesh() const override { return bShowMesh; }

		/**
		 * The bone overlay, drawn the way Persona draws it and for the same reasons.
		 *
		 * `SkeletalDebugRendering::DrawBones` is public Engine, so this is the editor's own skeleton
		 * renderer rather than a lookalike -- joint spheres sized from the bone chain, cones to each
		 * child, the root cone. It draws in `SDPG_Foreground`, so the bones are visible *through* the
		 * surface with the mesh still on; that is what the web's opacity slider is reaching for by
		 * fading the mesh, and it gets there without one.
		 *
		 * Persona's version is not reusable here for two reasons that are both structural rather than
		 * stylistic: it lives on `FAnimationViewportClient` (a Persona-private class) and it reads
		 * `UPersonaOptions`, the *animation editor's* user preferences. A Unreal Canvas preview inheriting
		 * whatever bone size someone set in Persona last week would be a setting arriving from a
		 * surface the user has no reason to connect to this one, so the config below is local and
		 * fixed. Hit proxies are left empty on purpose: bones are not selectable here, and a proxy per
		 * bone would put a click target over the mesh on a viewport whose click means orbit.
		 */
		virtual void Draw(FPrimitiveDrawInterface* PDI) const override
		{
			if (!bShowSkeleton || !PDI || !Component || !KeepAlive.IsValid())
			{
				return;
			}

			const int32 NumTransforms = Component->GetNumDrawTransform();
			if (NumTransforms == 0 || Component->SkeletonDrawMode == ESkeletonDrawMode::Hidden)
			{
				return;
			}

			// Indexed by bone, not packed: `DrawBones` looks every array up by *skeleton* index, and the
			// required-bone list below is a sparse subset of those. Default-constructed rather than
			// `AddUninitialized` (which is what Persona does): the loop only fills the required ones, and
			// the internals reach outside that set to find each bone's children.
			TArray<FTransform> WorldTransforms;
			WorldTransforms.SetNum(NumTransforms);
			TArray<FLinearColor> BoneColors;
			BoneColors.Init(SkeletonColor, NumTransforms);

			const TArray<FBoneIndexType>& DrawBoneIndices = Component->GetDrawBoneIndices();
			for (const FBoneIndexType BoneIndex : DrawBoneIndices)
			{
				if (WorldTransforms.IsValidIndex(BoneIndex))
				{
					WorldTransforms[BoneIndex] =
						Component->GetDrawTransform(BoneIndex) * Component->GetComponentTransform();
				}
			}

			FSkelDebugDrawConfig Config;
			Config.BoneDrawMode = EBoneDrawMode::All;
			Config.BoneDrawSize = GetBoneDrawSize();
			Config.bForceDraw = false;
			Config.bAddHitProxy = false;
			Config.bUseMultiColorAsDefaultColor = false;
			Config.DefaultBoneColor = SkeletonColor;
			Config.AffectedBoneColor = SkeletonColor;
			Config.SelectedBoneColor = SkeletonColor;
			Config.ParentOfSelectedBoneColor = SkeletonColor;

			SkeletalDebugRendering::DrawBones(
				PDI,
				Component->GetComponentLocation(),
				DrawBoneIndices,
				Component->GetReferenceSkeleton(),
				WorldTransforms,
				/*InSelectedBones*/ TArray<int32>(),
				BoneColors,
				/*HitProxies*/ TArray<TRefCountPtr<HHitProxy>>(),
				Config);
		}

	private:
		/**
		 * Joint sphere radius, in world units, derived from the subject rather than fixed.
		 *
		 * `FSkelDebugDrawConfig::BoneDrawSize` is a literal radius -- Persona hardcodes 1.0 and hangs a
		 * user slider off it. Unreal Canvas has no such slider and produces subjects across two orders of
		 * magnitude, from a scanned prop to a full character, so a constant would be either invisible or
		 * a ball of overlapping spheres. One percent of the bounds radius lands near 0.9 for a
		 * human-scale rig -- which is what Persona's default was chosen to look like -- and holds up at
		 * both ends.
		 */
		float GetBoneDrawSize() const
		{
			const USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
			const float Radius = Mesh ? static_cast<float>(Mesh->GetBounds().SphereRadius) : 0.f;
			return FMath::Clamp(Radius * 0.01f, 0.25f, 4.f);
		}

		void ApplyRecenter()
		{
			if (Component && Component->GetSkeletalMeshAsset())
			{
				Component->SetRelativeLocation(
					RecenterOffset(bRecentered, Component->GetSkeletalMeshAsset()->GetBounds()));
			}
		}

		FAdvancedPreviewScene* Scene = nullptr;
		UDebugSkelMeshComponent* Component = nullptr;
		TStrongObjectPtr<UObject> KeepAlive;
		bool bRecentered = false;
		bool bShowMesh = true;
		bool bShowSkeleton = false;
	};

#if UNREALCANVAS_HAS_GSPLAT
	class FUnrealCanvasSplatContent final : public IUnrealCanvasSceneContent
	{
	public:
		explicit FUnrealCanvasSplatContent(FAdvancedPreviewScene& InScene) : Scene(&InScene) {}

		virtual bool CanApply(UObject* Asset) const override { return Cast<UGaussianSplat>(Asset) != nullptr; }

		virtual void Apply(UObject* Asset) override
		{
			UGaussianSplat* Splat = CastChecked<UGaussianSplat>(Asset);
			KeepAlive = TStrongObjectPtr<UGaussianSplat>(Splat);

			if (!Component)
			{
				Component = NewObject<UGaussianSplatComponent>(GetTransientPackage(), NAME_None, RF_Transient);

				// Before registration, not after: the splat view extension early-outs on a null asset at
				// OnRegister and never looks again, so a component registered empty renders nothing for
				// the rest of its life -- silently, with the asset correctly assigned.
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
			KeepAlive.Reset();
		}

		virtual bool IsShowing() const override { return KeepAlive.IsValid() && Component && Component->IsVisible(); }

		virtual FBoxSphereBounds GetVisibleBounds() const override
		{
			return Component ? Component->Bounds : FallbackBounds();
		}

		virtual bool WantsSplatEnvironment() const override { return true; }

		/** Closer than a mesh's default: a reconstruction's bounds include a halo of near-transparent
		 *  outliers that the eye does not read as part of the subject, so framing the true bounds puts
		 *  the subject in the middle distance. */
		virtual float GetFramingDistanceMultiplier() const override { return 1.6f; }

	private:
		FAdvancedPreviewScene* Scene = nullptr;
		UGaussianSplatComponent* Component = nullptr;
		TStrongObjectPtr<UGaussianSplat> KeepAlive;
	};
#endif // UNREALCANVAS_HAS_GSPLAT
}

FUnrealCanvasSceneContentRegistry& FUnrealCanvasSceneContentRegistry::Get()
{
	static FUnrealCanvasSceneContentRegistry Instance;
	return Instance;
}

void FUnrealCanvasSceneContentRegistry::Register(FName Name, FFactory Factory)
{
	const bool bAlready = Entries.ContainsByPredicate([Name](const FEntry& Entry) { return Entry.Name == Name; });
	if (bAlready)
	{
		UE_LOGF(LogUnrealCanvasViewers, Warning,
			"[UnrealCanvasViewers] Scene content handler '%ls' is already registered; ignoring the duplicate.",
			*Name.ToString());
		return;
	}

	Entries.Add({Name, MoveTemp(Factory)});
}

void FUnrealCanvasSceneContentRegistry::Unregister(FName Name)
{
	Entries.RemoveAll([Name](const FEntry& Entry) { return Entry.Name == Name; });
}

TArray<FUnrealCanvasSceneContentHandle> FUnrealCanvasSceneContentRegistry::MakeHandlers(FAdvancedPreviewScene& Scene) const
{
	TArray<FUnrealCanvasSceneContentHandle> Handlers;
	Handlers.Reserve(Entries.Num());

	for (const FEntry& Entry : Entries)
	{
		if (Entry.Factory)
		{
			Handlers.Add(FUnrealCanvasSceneContentHandle{Entry.Name, Entry.Factory(Scene)});
		}
	}

	return Handlers;
}

TArray<FName> FUnrealCanvasSceneContentRegistry::GetRegisteredNames() const
{
	TArray<FName> Names;
	Names.Reserve(Entries.Num());

	for (const FEntry& Entry : Entries)
	{
		Names.Add(Entry.Name);
	}

	return Names;
}

void UnrealCanvasSceneContent::RegisterBuiltInHandlers()
{
	static bool bRegistered = false;
	if (bRegistered)
	{
		return;
	}
	bRegistered = true;

	FUnrealCanvasSceneContentRegistry& Registry = FUnrealCanvasSceneContentRegistry::Get();

	Registry.Register(TEXT("UnrealCanvasStaticMesh"),
		[](FAdvancedPreviewScene& Scene) -> TSharedRef<IUnrealCanvasSceneContent> { return MakeShared<FUnrealCanvasStaticMeshContent>(Scene); });

	Registry.Register(TEXT("UnrealCanvasSkeletalMesh"),
		[](FAdvancedPreviewScene& Scene) -> TSharedRef<IUnrealCanvasSceneContent> { return MakeShared<FUnrealCanvasSkeletalMeshContent>(Scene); });

#if UNREALCANVAS_HAS_GSPLAT
	Registry.Register(TEXT("UnrealCanvasGaussianSplat"),
		[](FAdvancedPreviewScene& Scene) -> TSharedRef<IUnrealCanvasSceneContent> { return MakeShared<FUnrealCanvasSplatContent>(Scene); });
#endif
}
