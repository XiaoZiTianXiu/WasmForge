// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasScenePreviewFactory.h"

#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasResultPresentation.h"
#include "SUnrealCanvasScenePreview.h"

FName FUnrealCanvasScenePreviewFactory::StaticFactoryName()
{
	static const FName Name(TEXT("UnrealCanvasScenePreview"));
	return Name;
}

bool FUnrealCanvasScenePreviewFactory::CanPreview(const FUnrealCanvasPreviewContext& Context) const
{
	if (Context.AbsoluteFilePath.IsEmpty())
	{
		return false;
	}

	/**
	 * Stills only, and a scene is not one.
	 *
	 * The same decline the media factory makes and for a stronger reason than symmetry. A `bStillOnly`
	 * hole is a versions strip cell or a grid cell -- ninety-six pixels -- and what this factory builds
	 * for one is a full `FAdvancedPreviewScene` with a viewport client, an import, and a slot out of the
	 * live-media pool taken from the viewer the user is actually looking at. A ten-version mesh node
	 * would open ten of them to draw ten thumbnails.
	 *
	 * `UnrealCanvasBoardPreview::ContextFor` retargets such a context at the version's poster frame before the
	 * registry sees it, so this only fires for a result whose entry recorded no thumbnail -- and for that
	 * one the honest cell is the version number, not a spinning viewport. Missing here while the media
	 * factory had it is why the corpus audit could report every `.glb` cell as resolved.
	 */
	if (Context.bStillOnly)
	{
		return false;
	}

	const FString Extension = Context.FileExtension.IsEmpty()
		? UnrealCanvasFileTypes::GetExtension(Context.AbsoluteFilePath)
		: Context.FileExtension.ToLower();

	const FUnrealCanvasConversionKindDesc* Desc = UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(Extension);
	if (!Desc)
	{
		return false;
	}

	// The hash is not a nicety here, it is the address. A cache entry is keyed by (content hash,
	// recipe), so a result that cannot name a hash has no entry and no way to get one -- and a guessed
	// key would resolve to some *other* artifact's entry and mount it with no sign anything went
	// wrong. Declining is the honest answer, and the node then reports "no viewer" rather than showing
	// the wrong model. Kinds with a transient importer (pre-run uploads) do not need one.
	return UUnrealCanvasAssetConversionCache::IsValidArtifactHash(Context.ContentHash)
		|| static_cast<bool>(Desc->TransientImport);
}

TSharedRef<SWidget> FUnrealCanvasScenePreviewFactory::MakePreview(const FUnrealCanvasPreviewContext& Context)
{
	return SNew(SUnrealCanvasScenePreview)
		.FilePath(Context.AbsoluteFilePath)
		.ContentHash(Context.ContentHash)
		// Identity for the live-media report only. Unreal Canvas's layout puts a handful of names inside
		// per-version directories, so two tiles on one canvas are routinely both `mesh.glb`.
		.NodeId(Context.NodeId)
		// Which VERSION this is, so a captured angle can be filed against it. Empty for anything not
		// addressed in the per-version tree, which the widget reads as "capture unavailable".
		.CacheEntry(Context.CacheEntry)
		.MaxDim(Context.DesiredMaxDim)
		// A caller that granted live media has already decided this viewer matters -- maximized, or the
		// selected node's details panel -- so it outranks every tile in the budget.
		.BasePriority(Context.bAllowLiveMedia ? UnrealCanvasLiveMedia::ForegroundPriority : 0)
		// Whatever the host says this tile is worth right now -- selection, typically. Passed through
		// rather than interpreted: the factory has no way to know why one tile outranks another.
		.PriorityBonus(Context.LiveMediaBonus)
		// Orbiting is the whole point of a 3D viewer, but only where the mouse is actually this
		// widget's: in a node tile a drag is a node move and the wheel is the canvas zoom.
		.AllowNavigation(Context.bAllowNavigation)
		// What the tile draws instead of an empty box when the budget refuses it a slot. Built here
		// because the context -- and so the version this result came from -- is the factory's to know;
		// the viewport's job is to draw what it is handed, not to learn what a canvas is.
		.StandInFactory(UnrealCanvasResultPresentation::MakeSlotStandInFactory(Context));
}

TSharedPtr<IUnrealCanvasNavigablePreview> FUnrealCanvasScenePreviewFactory::GetNavigation(const TSharedRef<SWidget>& Widget) const
{
	// Sound because the contract is "a widget THIS factory made", and MakePreview above has exactly one
	// return. There is no RTTI to check with, and a host passing something else is a caller bug rather
	// than a runtime case.
	return StaticCastSharedRef<SUnrealCanvasScenePreview>(Widget);
}

TSharedPtr<IUnrealCanvasPreviewControls> FUnrealCanvasScenePreviewFactory::GetControls(const TSharedRef<SWidget>& Widget) const
{
	// Same cast, same justification as GetNavigation above.
	return StaticCastSharedRef<SUnrealCanvasScenePreview>(Widget);
}
