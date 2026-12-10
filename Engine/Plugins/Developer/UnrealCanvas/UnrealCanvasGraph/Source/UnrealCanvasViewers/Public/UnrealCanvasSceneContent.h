// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/BoxSphereBounds.h"

class FAdvancedPreviewScene;
class FPrimitiveDrawInterface;
class UObject;

/**
 * One class of 3D thing a preview viewport can show.
 *
 * The routing question this answers is "what class is this asset", never "which node made it" -- a
 * glTF that imported as a `USkeletalMesh` and one that imported as a `UStaticMesh` came out of the
 * same node kind and the same file extension, and only the import result tells them apart. So the
 * viewport is a router with no knowledge of what it is routing: it hands each registered handler the
 * loaded asset and the first one that claims it owns the scene from then on.
 *
 * Each handler owns its own component and its own keep-alive reference to the asset. That is what
 * makes the contract safe to extend: a new handler cannot leave stale geometry in someone else's
 * component, and a handler that fails to claim an asset has nothing in the scene to clean up.
 *
 * The optional methods below all have working defaults, so a minimal handler is `CanApply` + `Apply`
 * + `Hide` + `IsShowing` + `GetVisibleBounds`.
 *
 * NOTE, and it is a real one: UnrealCanvasBridge's hole punch has a near-identical contract of its own
 * (`IUnrealCanvasPunchContentHandler`), with the same three built-in handlers welded into a 1919-line
 * viewport file. This is a deliberate second copy rather than a shared one, because unifying them
 * means editing UnrealCanvasBridge -- which cannot be compile-verified from a workspace that does not
 * enable it -- and because the punch is being retired: in a pure-Slate UI the viewer *is* the widget,
 * so there is no rect channel, no compositor, and nothing for the punch's version to do. When the
 * punch goes, this becomes the only copy. If it has not gone by the time a fourth content class is
 * wanted, that is the moment to collapse them.
 */
class IUnrealCanvasSceneContent
{
public:
	virtual ~IUnrealCanvasSceneContent() = default;

	/** True when this handler can show the asset. Asked of every handler in registration order. */
	virtual bool CanApply(UObject* Asset) const = 0;

	/** Put the asset in the scene, creating the component on first use. Only called after CanApply. */
	virtual void Apply(UObject* Asset) = 0;

	/** Take it off screen and release the keep-alive, so the cache's LRU can reclaim the entry. */
	virtual void Hide() = 0;

	/** True when this handler is the one currently showing something. */
	virtual bool IsShowing() const = 0;

	/** Bounds of what is on screen, for framing. */
	virtual FBoxSphereBounds GetVisibleBounds() const = 0;

	/**
	 * True when this content is self-lit and wants the bare void -- no floor, no environment.
	 *
	 * A property of the content rather than a viewport setting, because the two kinds genuinely
	 * disagree: a splat carries its own lighting and a floor plane slices any subject reconstructed
	 * at or below the origin, while a mesh without the lighting profile reads as a silhouette.
	 */
	virtual bool WantsSplatEnvironment() const { return false; }

	/** How far back to sit when framing, as a multiple of the bounds radius. Splats reconstruct with
	 *  a halo of low-opacity outliers, so they want more room than a mesh. */
	virtual float GetFramingDistanceMultiplier() const { return 2.3f; }

	/** Move the content so it is centred on the origin with its base at Z=0. A component offset, so a
	 *  skeleton overlay moves with its mesh. */
	virtual void SetRecentered(bool bInRecentered) {}

	/**
	 * Draw whatever this content wants over the scene that is not geometry -- a bone overlay, a bounds
	 * box. Called once a frame, only for the handler that is showing.
	 *
	 * On the handler rather than on the viewport client, and that is the same decision the rest of this
	 * interface makes: the client is a router with no content knowledge, and a client that drew bones
	 * would have to know which content class has them. It also means the thing that owns the component
	 * is the thing that reads it, so there is no window where a handler has stood down and something
	 * else is still drawing from its transforms.
	 */
	virtual void Draw(class FPrimitiveDrawInterface* PDI) const {}

	/** True when the host should offer skeleton controls -- the bone overlay and the surface toggle. */
	virtual bool SupportsSkeletonControls() const { return false; }

	/** Draw the bone overlay. Meaningless unless SupportsSkeletonControls. */
	virtual void SetShowSkeleton(bool bShow) {}
	virtual bool IsShowingSkeleton() const { return false; }

	/** Draw the surface, or only the bones. Meaningless unless SupportsSkeletonControls. */
	virtual void SetShowMesh(bool bShow) {}
	virtual bool IsShowingMesh() const { return true; }
};

/**
 * A built handler and the name it was registered under.
 *
 * Paired rather than returned as two parallel arrays because the name is not decoration: it is what a
 * viewport reports as "which handler took this", and that report is the only external evidence that a
 * rigged glTF went to the skeletal handler rather than quietly falling back to the static one. Two
 * arrays kept in step by convention is an invariant that breaks silently the first time a handler
 * declines to build; a pair cannot come apart.
 */
struct FUnrealCanvasSceneContentHandle
{
	FName Name;
	TSharedRef<IUnrealCanvasSceneContent> Content;
};

/**
 * The handlers a preview viewport builds itself from.
 *
 * Flat, and asked in registration order rather than keyed by conversion kind: `CanApply` already
 * answers the routing question with the one fact that decides it (the asset's class), so a second
 * key would only be a chance for the two to disagree. It also means a module that adds a conversion
 * kind and a module that adds a way to *show* something are independent -- which is the point,
 * because those are different questions and today they happen to have the same answers.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasSceneContentRegistry
{
public:
	/** Builds a handler bound to one scene. Called once per viewport, per registration. */
	using FFactory = TFunction<TSharedRef<IUnrealCanvasSceneContent>(FAdvancedPreviewScene&)>;

	static FUnrealCanvasSceneContentRegistry& Get();

	/** `Name` is for diagnostics and for replacing a registration; duplicates are refused. */
	void Register(FName Name, FFactory Factory);
	void Unregister(FName Name);

	/** One handler per registration, bound to the given scene. What a viewport calls on construction. */
	TArray<FUnrealCanvasSceneContentHandle> MakeHandlers(FAdvancedPreviewScene& Scene) const;

	TArray<FName> GetRegisteredNames() const;

private:
	struct FEntry
	{
		FName Name;
		FFactory Factory;
	};

	TArray<FEntry> Entries;
};

namespace UnrealCanvasSceneContent
{
	/** Registers the static-mesh, skeletal-mesh and (where the plugin exists) Gaussian-splat handlers.
	 *  Idempotent; called from the module's startup. */
	UNREALCANVASVIEWERS_API void RegisterBuiltInHandlers();
}
