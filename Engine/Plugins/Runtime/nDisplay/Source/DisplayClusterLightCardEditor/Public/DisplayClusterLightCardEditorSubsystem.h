// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterLightCardEditorScriptTypes.h"
#include "EditorSubsystem.h"
#include "StageActor/DisplayClusterPositionalParams.h"

#include "DisplayClusterLightCardEditorSubsystem.generated.h"

#define UE_API DISPLAYCLUSTERLIGHTCARDEDITOR_API

class ADisplayClusterChromakeyCardActor;
class ADisplayClusterLightCardActor;
class ADisplayClusterRootActor;
class UDisplayClusterLightCardTemplate;
class UTextureRenderTarget2D;

/**
 * Script API for nDisplay light cards, flags, UV light cards and chromakey cards on a stage, and for the In-Camera VFX
 * Light Card Editor (templates, labels, view). Every function that changes a card or stage records one undo transaction
 * that Multi-User replicates. List cards with unreal.DisplayClusterBlueprintLib.find_light_cards_for_root_actor /
 * find_chromakey_cards_for_root_actor, duplicate them with duplicate_light_cards, and delete them with
 * unreal.EditorActorSubsystem.destroy_actor. Edit other card properties with edit_property() or inside
 * unreal.ScopedEditorTransaction; set_editor_property() alone is not undoable and does not reach render nodes.
 * Failures raise (RuntimeError in Python), including a null card, stage, template or render target argument.
 */
UCLASS(MinimalAPI)
class UDisplayClusterLightCardEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	// Cards (DisplayClusterLightCardEditorSubsystem_Cards.cpp)

	/** Spawns a light card, flag or UV light card on the stage at Position, as the Light Card Editor does: starts from
	 *  Template, or from the project's default light card / flag template when Template is null, and applies the
	 *  project's label settings. The card is added to the stage (not attached to it). UV light cards ignore Position's
	 *  latitude/longitude and are placed at UV (0.5, 0.5); set uv_coordinates to move them.
	 *  Raises if RootActor is null or not in an editor world, or Template's actor isn't a light card. */
	UFUNCTION(meta = (PythonCallable))
	UE_API ADisplayClusterLightCardActor* SpawnLightCard(ADisplayClusterRootActor* RootActor, const FDisplayClusterPositionalParams& Position,
		EDisplayClusterLightCardType Type = EDisplayClusterLightCardType::LightCard,
		UDisplayClusterLightCardTemplate* Template = nullptr);

	/** Spawns a chromakey card on the stage and makes the given ICVFX cameras (component names; empty = every ICVFX camera
	 *  of the stage) use it. The card takes the cameras' chromakey color.
	 *  Raises if RootActor is null or a camera name isn't an ICVFX camera of the stage. */
	UFUNCTION(meta = (PythonCallable))
	UE_API ADisplayClusterChromakeyCardActor* SpawnChromakeyCard(ADisplayClusterRootActor* RootActor, const FDisplayClusterPositionalParams& Position,
		const TArray<FString>& ICVFXCameras);

	/** Raises if LightCard is null. */
	UFUNCTION(meta = (PythonCallable))
	UE_API EDisplayClusterLightCardType GetLightCardType(ADisplayClusterLightCardActor* LightCard);

	/** Converts a card between light card, flag and UV light card, keeping its other properties. Raises for chromakey cards
	 *  set to UVLightCard (the editor doesn't allow chromakey in UV space) and for a null card. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetLightCardType(ADisplayClusterLightCardActor* LightCard, EDisplayClusterLightCardType Type);

	/** Adds a light card or chromakey card to a stage, removing it from its current stage first.
	 *  Raises if either argument is null. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void AddLightCardToStage(ADisplayClusterLightCardActor* LightCard, ADisplayClusterRootActor* RootActor);

	/** Removes a card from its stage without deleting it. Raises if the card isn't on a stage. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RemoveLightCardFromStage(ADisplayClusterLightCardActor* LightCard);

	/** Raises for UV light cards (they're positioned by uv_coordinates). */
	UFUNCTION(meta = (PythonCallable))
	UE_API FDisplayClusterPositionalParams GetLightCardPosition(ADisplayClusterLightCardActor* LightCard);

	/** Moves, spins and scales a card in one transaction. Raises for UV light cards and null cards. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetLightCardPosition(ADisplayClusterLightCardActor* LightCard, const FDisplayClusterPositionalParams& Position);

	/** The card position that puts a card flush on the stage geometry in the direction of WorldLocation, as seen from the
	 *  stage's view origin. Raises if RootActor is null or the stage has no geometry in that direction. */
	UFUNCTION(meta = (PythonCallable))
	UE_API FDisplayClusterPositionalParams WorldLocationToLightCardPosition(ADisplayClusterRootActor* RootActor, const FVector& WorldLocation);

	/** World transform of a card at Position on the stage. */
	UFUNCTION(meta = (PythonCallable))
	UE_API FTransform LightCardPositionToWorldTransform(ADisplayClusterRootActor* RootActor, const FDisplayClusterPositionalParams& Position);

	/** The card position under ViewPoint in the Light Card Editor view with this projection, using the editor's default
	 *  camera (its "reset view"). ViewPoint is normalized: (0,0) top-left, (1,1) bottom-right.
	 *  Raises for the UV projection (use uv_coordinates directly), out-of-range points, and points that miss the stage. */
	UFUNCTION(meta = (PythonCallable))
	UE_API FDisplayClusterPositionalParams ViewPointToLightCardPosition(ADisplayClusterRootActor* RootActor, EDisplayClusterLightCardEditorProjection Projection, const FVector2D& ViewPoint);

	/** Light card label settings (project-wide), as last set here or by the Light Card Editor toolbar. */
	UFUNCTION(meta = (PythonCallable))
	UE_API FDisplayClusterLightCardLabelSettings GetLightCardLabelSettings();

	/** Stores the label settings for the project and applies them to every card of the stage, like the toolbar's label
	 *  toggle. Transacted. Raises if RootActor is null or Scale <= 0. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetLightCardLabelSettings(ADisplayClusterRootActor* RootActor, const FDisplayClusterLightCardLabelSettings& Settings);

public:
	// Templates (DisplayClusterLightCardEditorSubsystem_Templates.cpp)

	/** Saves a copy of a light card as a new template asset at AssetPath (/Game/... package path), without dialogs. The
	 *  asset is created dirty; save it with unreal.EditorAssetLibrary.save_asset. Spawn from it with SpawnLightCard.
	 *  Raises if LightCard is null, AssetPath is invalid, an asset already exists there, or the folder isn't writable.
	 *  Not transacted (asset creation). */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterLightCardTemplate* CreateLightCardTemplate(ADisplayClusterLightCardActor* LightCard, const FString& AssetPath);

	/** Every light card template asset in the project (loads them), or only the current user's favorites. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<UDisplayClusterLightCardTemplate*> GetLightCardTemplates(bool bFavoritesOnly = false);

	/** Raises if Template is null. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsLightCardTemplateFavorite(UDisplayClusterLightCardTemplate* Template);

	/** Per-user preference, saved immediately; not transacted (like the template list's star). Raises if Template is null. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetLightCardTemplateFavorite(UDisplayClusterLightCardTemplate* Template, bool bFavorite);

public:
	// View (DisplayClusterLightCardEditorSubsystem_View.cpp)

	/** The Light Card Editor view projection that new editors open with (and that open editors show). */
	UFUNCTION(meta = (PythonCallable))
	UE_API EDisplayClusterLightCardEditorProjection GetLightCardEditorProjection();

	/** Saves the projection as the user's Light Card Editor setting and applies it to every open Light Card Editor.
	 *  Not transacted (view state). */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetLightCardEditorProjection(EDisplayClusterLightCardEditorProjection Projection);

	/** Renders the stage and its light cards with the Light Card Editor's projection into RenderTarget (its size is the
	 *  image size), synchronously, without the editor being open. Write it to disk with
	 *  unreal.RenderingLibrary.export_render_target. Raises if an argument is null or RenderTarget has zero size. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RenderStageProjection(ADisplayClusterRootActor* RootActor, EDisplayClusterLightCardEditorProjection Projection, UTextureRenderTarget2D* RenderTarget);
};

#undef UE_API
