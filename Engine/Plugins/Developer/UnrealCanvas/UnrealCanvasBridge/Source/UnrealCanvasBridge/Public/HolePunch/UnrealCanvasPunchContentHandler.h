// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Display-handler contract for the hole-punch viewport (Topic 2 of the
// native-viewers design). Each convertible artifact kind supplies handlers
// that know how to SHOW a loaded asset inside the punch's preview scene; the
// viewport client stops owning per-kind display logic and becomes a router:
// resolve by view kind → load → first handler whose CanApply accepts the
// asset class applies it, every other handler hides.
//
// Registration is per view kind:
//   FUnrealCanvasPunchHandlerRegistry::Register(TEXT("splat"),
//       [](FAdvancedPreviewScene& Scene) { return MakeShared<FMySplatHandler>(Scene); });
// UnrealCanvasBridge registers its built-ins (splat, static mesh, skeletal mesh)
// from the punch viewport translation unit. A kind may register several
// factories: the mesh recipe legitimately produces UStaticMesh OR
// USkeletalMesh, routed by CanApply at apply time.
//
// Cross-module: this header is Public/ and the registry is exported. A new
// kind from another plugin is three registrations: this handler factory (how
// to SHOW the loaded asset), a conversion-kind descriptor on
// UUnrealCanvasAssetConversionCache (extensions/recipe + how to IMPORT), and a
// web-side FILE_TYPES entry (which files punch). The punch client resolves
// registered kinds generically.

#pragma once

#include "CoreMinimal.h"

class FAdvancedPreviewScene;
class UDebugSkelMeshComponent;
class UMaterialInterface;

class IUnrealCanvasPunchContentHandler
{
public:
	virtual ~IUnrealCanvasPunchContentHandler() = default;

	/** Class-routed dispatch: can this handler display the loaded asset? */
	virtual bool CanApply(UObject* Asset) const = 0;

	/** Show the asset (create/reuse this handler's scene components). The
	 *  router guarantees every OTHER handler's Hide() runs in the same pass. */
	virtual void Apply(UObject* Asset) = 0;

	/** Show the asset with the other parts of its import (a GLB or FBX with several
	 *  objects converts to one static mesh each), each where it was authored, framed
	 *  and recentered as one. Handlers without parts show the asset alone. */
	virtual void ApplyParts(UObject* Asset, TConstArrayView<UObject*> /*Parts*/) { Apply(Asset); }

	/** Another handler (or no content) owns the display now. Must also drop
	 *  any keep-alive asset references so cache eviction can reclaim them. */
	virtual void Hide() = 0;

	/** Currently displaying content (drives convergence checks and F-framing). */
	virtual bool IsShowing() const = 0;

	/** World-space bounds of the displayed content — camera framing and the
	 *  F / focus-selected escape hatch. Only meaningful while IsShowing(). */
	virtual FBoxSphereBounds GetVisibleBounds() const = 0;

	/** Presentation preferences the router applies scene-wide. Splats are
	 *  self-lit: floor and HDRI backdrop off. */
	virtual bool WantsSplatEnvironment() const { return false; }

	/** "Center mesh at ground" display transform (screen-space preference
	 *  mirrored from the web). Kinds where it is meaningless ignore it. */
	virtual void SetRecentered(bool /*bRecentered*/) {}

	/** Map views that are a material rather than a render mode (the UV
	 *  checker): draw every slot with this material, or the content's own when
	 *  null. The material is owned by the caller. Kinds without slots ignore it. */
	virtual void SetOverrideMaterial(UMaterialInterface* /*Material*/) {}

	/** Camera distance as a multiple of the content's bounding radius. */
	virtual float GetFramingDistanceMultiplier() const { return 2.3f; }

	/** Skeleton-controls contract: handlers displaying rigged content opt in,
	 *  and the punch toolbar's Skeleton/Mesh toggles + the bone overlay bind
	 *  to whichever showing handler supports them. */
	virtual bool SupportsSkeletonControls() const { return false; }
	virtual void SetShowMesh(bool /*bShow*/) {}
	virtual UDebugSkelMeshComponent* GetDebugSkelComponent() const { return nullptr; }
};

/** View-kind → handler factories. Static registry, same lifetime pattern as
 *  the conversion-kind registry on UUnrealCanvasAssetConversionCache. */
class UNREALCANVASBRIDGE_API FUnrealCanvasPunchHandlerRegistry
{
public:
	using FFactory = TFunction<TSharedRef<IUnrealCanvasPunchContentHandler>(FAdvancedPreviewScene&)>;

	static void Register(const FString& ViewKind, FFactory Factory);

	/** All factories for a view kind, in registration order. */
	static const TArray<FFactory>* Find(const FString& ViewKind);

	/** Every registered view kind (handler construction at client startup). */
	static TArray<FString> GetViewKinds();

private:
	static TMap<FString, TArray<FFactory>>& Get();
};
