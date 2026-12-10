// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "LevelEditorSubsystem.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "WorldPartition/WorldPartitionBlueprintLibrary.h"

#include "LevelToolset.generated.h"

class AActor;
class ALevelInstance;
class AStaticMeshActor;
class UDataLayerAsset;
class UDataLayerEditorSubsystem;
class UDataLayerInstance;
class UEditorActorSubsystem;
class ULevelEditorSubsystem;
class UPrimitiveComponent;
class UStaticMeshEditorSubsystem;
class UUnrealEditorSubsystem;
class UWorld;

/** Search criteria for ULevelToolset::FindActors. */
USTRUCT()
struct FActorSearchFilter
{
	GENERATED_BODY()

	/** If set, only searches this actor and its children. Restricts the search to loaded actors. */
	UPROPERTY()
	TObjectPtr<AActor> Root = nullptr;

	/** If set, only returns actors whose label contains this string (case-insensitive). */
	UPROPERTY()
	FString Name;

	/** If set, only returns actors of this type, or actors that implement it when it is an
	 *  interface class. */
	UPROPERTY()
	TObjectPtr<UClass> ActorType = nullptr;

	/** If set, only returns actors that have this Actor tag. Restricts the search to loaded actors. */
	UPROPERTY()
	FString Tag;

	/** If set, only returns actors whose bounds overlap this world-space AABB. */
	UPROPERTY()
	FBox Bounds;

	/** If set, bounds checks use a native physics overlap query restricted to these channels.
	 *  Restricts the search to loaded actors. */
	UPROPERTY()
	TArray<TEnumAsByte<EObjectTypeQuery>> CollisionChannels;

	/** If set, only returns actors assigned to the data layer asset at this content path
	 *  (e.g. "/Game/DataLayers/Audio"). */
	UPROPERTY()
	FString DataLayer;

	/** If set, returns the actors saved in the level at this path instead of the scene's, without loading the
	 *  level or its actors. The actors of the levels it places aren't included. Can't be combined with Root, Tag,
	 *  CollisionChannels or bLoadedOnly. */
	UPROPERTY()
	FString LevelPackage;

	/** If true, only returns loaded actors, without reading the descriptors of unloaded World Partition actors. Can't be
	 *  combined with LevelPackage, which reads saved actors. */
	UPROPERTY()
	bool bLoadedOnly = false;
};

/** The folders that one owner holds, as the outliner shows them. */
USTRUCT()
struct FSceneFolderGroup
{
	GENERATED_BODY()

	/** The level instance whose contents hold these folders. Unset for the world's own folders. */
	UPROPERTY()
	FActorDesc LevelInstance;

	/** The folder paths, relative to LevelInstance when that is set. */
	UPROPERTY()
	TArray<FString> Paths;
};

/** The first blocking hit of ULevelToolset::TraceWorld or ULevelToolset::SweepWorld. */
USTRUCT()
struct FTraceWorldHit
{
	GENERATED_BODY()

	/** The distance travelled from the trace start to the hit. */
	UPROPERTY()
	float Distance = 0.0f;

	/** True when the trace starts inside the hit. Distance is then 0, and Location and Normal are not a surface contact. */
	UPROPERTY()
	bool bStartPenetrating = false;

	/** The actor that was hit, or the actor that manages it when the hit is an instance with no actor of its own. */
	UPROPERTY()
	TObjectPtr<AActor> Actor = nullptr;

	/** The component of Actor that was hit. */
	UPROPERTY()
	TObjectPtr<UPrimitiveComponent> Component = nullptr;

	/** The point of contact on the hit surface in world space. */
	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	/** The surface normal at Location in world space. */
	UPROPERTY()
	FVector Normal = FVector::ZeroVector;
};

/** Completes with a level instance. */
UCLASS()
class ULevelInstanceAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(ALevelInstance* InValue);

	UPROPERTY()
	TObjectPtr<ALevelInstance> Value;
};

/**
 * Provides tools for working with the currently loaded level, including loading levels, placing,
 * replacing, and removing actors, organizing and hiding actors in the outliner, looking up an OFPA
 * actor's asset path, and managing the world's data layers.
 */
UCLASS(BlueprintType, MinimalAPI)
class ULevelToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	//~ Begin UToolsetDefinition Interface
	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface

	/**
	 * Loads a level in the editor, closing the current one.
	 * @param LevelPath The path to the level asset.
	 * @param UnsavedChangesPolicy What to do if there are unsaved level changes: Fail raises an error naming them, Save saves
	 *        them first, Discard loses them.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void LoadLevel(const FString& LevelPath, ELevelEditorUnsavedChangesPolicy UnsavedChangesPolicy = ELevelEditorUnsavedChangesPolicy::Fail);

	/**
	 * Creates a new empty level asset and opens it in the editor.
	 * @param LevelPath The content path for the new level asset (e.g. "/Game/Maps/MyLevel").
	 * @param bWorldPartition If true, the new level is a partitioned (World Partition) world. If
	 *        false, a regular non-partitioned level.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void CreateLevel(const FString& LevelPath, bool bWorldPartition = false);

	/**
	 * Returns the path to the current level asset.
	 * @return The name of the loaded level, if any.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static FString GetCurrentLevel();

	/**
	 * Returns all available collision channels, for use in collision-based actor searches.
	 * @return All collision channels configured for the project.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TArray<TEnumAsByte<EObjectTypeQuery>> GetCollisionChannels();

	/**
	 * Searches the scene for actors that match specific criteria. Actors removed from the scene
	 * are not returned, even before the level is saved, unless Filter.LevelPackage is set, which
	 * reads the level's saved state.
	 * @param Filter The search criteria. Defaults to matching every actor in the level.
	 * @return The actor descriptors that match the criteria.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TArray<FActorDesc> FindActors(const FActorSearchFilter& Filter = FActorSearchFilter());

	/**
	 * Creates a new instance of the specified Actor class at the specified transform. A class the project's class filter hides is refused.
	 * An actor of that class may still be placeable through an asset the project exposes that spawns it, with AddToSceneFromAsset,
	 * and a project toolset may offer the lookup from the class to that asset.
	 * @param ActorType The Actor class to instantiate.
	 * @param Name The name of the actor instance.
	 * @param Xform The transform for the new actor. Parent-local when Parent is set; world-space
	 *        otherwise.
	 * @param Parent If set, the new actor will be a child of this actor. If unset the actor will
	 *        be a child of the world.
	 * @param bSnapToGround If true, adjusts the actor's Z position so the bottom of its bounding
	 *        box rests on the ground.
	 * @param bAllowSingletonDuplicate Some actors (e.g. DirectionalLight) are singleton-by-convention.
	 *        Set this to true to allow creating multiple instances of these actors.
	 * @return The created actor, or None if creation was unsuccessful.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static AActor* AddToSceneFromClass(
		UClass* ActorType, const FString& Name, const FTransform& Xform,
		AActor* Parent = nullptr, bool bSnapToGround = false, bool bAllowSingletonDuplicate = false);

	/**
	 * Creates a new actor in the scene from an asset. An asset the project's permissions hide is refused like a missing one.
	 * @param AssetPath The path to the asset to spawn (e.g. "/Game/Blueprints/MyActor").
	 * @param Name The name of the actor instance.
	 * @param Xform The transform for the new actor. Parent-local when Parent is set; world-space
	 *        otherwise.
	 * @param Parent If set, the new actor will be a child of this actor. If unset the actor will
	 *        be a child of the world.
	 * @param bSnapToGround If true, adjusts the actor's Z position so the bottom of its bounding
	 *        box rests on the ground.
	 * @param bAllowSingletonDuplicate Some actors (e.g. DirectionalLight) are singleton-by-convention.
	 *        Set this to true to allow creating multiple instances of these actors.
	 * @return The created actor, or None if creation was unsuccessful.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static AActor* AddToSceneFromAsset(
		const FString& AssetPath, const FString& Name, const FTransform& Xform,
		AActor* Parent = nullptr, bool bSnapToGround = false, bool bAllowSingletonDuplicate = false);

	/**
	 * Replaces actors in the scene with new instances of a native Actor class, matching the
	 * editor's "Replace Selected Actors With..." command.
	 *
	 * Preserves each actor's world transform, World Partition identity (actor guid and external
	 * package), and layers, and reattaches its former parent and children. Does not preserve the
	 * outliner folder path, Actor tags, or data layer assignments.
	 *
	 * @param Actors The actors to replace.
	 * @param ActorType The Actor class to create in their place. Must have a registered actor
	 *        factory that can create instances without a source asset (e.g. lights, empty actors);
	 *        asset-backed classes such as StaticMeshActor should use ReplaceActorsWithAsset instead.
	 * @return The newly created actors, in the order their originals were given.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static TArray<AActor*> ReplaceActorsWithClass(const TArray<AActor*>& Actors, UClass* ActorType);

	/**
	 * Replaces actors in the scene with new actors created from an asset (e.g. a static mesh,
	 * Blueprint, or particle system), matching the editor's "Replace Selected Actors With..."
	 * command.
	 *
	 * Preserves each actor's world transform, World Partition identity (actor guid and external
	 * package), and layers, and reattaches its former parent and children. Does not preserve the
	 * outliner folder path, Actor tags, or data layer assignments.
	 *
	 * @param Actors The actors to replace.
	 * @param AssetPath The content path of the asset to spawn from (e.g. "/Game/Meshes/Rock").
	 * @param bCopySourceProperties If true and the asset is a Blueprint that shares a native
	 *        parent with a replaced actor's class, copies over that actor's property values.
	 * @return The newly created actors, in the order their originals were given.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static TArray<AActor*> ReplaceActorsWithAsset(
		const TArray<AActor*>& Actors, const FString& AssetPath, bool bCopySourceProperties = true);

	/**
	 * Deletes an actor from the scene.
	 * @param Actor The actor to remove.
	 * @return True if the actor was removed.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static bool RemoveFromScene(AActor* Actor);

	/**
	 * Returns all folders currently in use in the outliner, including those inside level instances.
	 *
	 * Includes all intermediate parent paths. For example, if an actor is assigned to
	 * "Lighting/Spotlights", both "Lighting" and "Lighting/Spotlights" are returned.
	 *
	 * @param Name If set, only folders whose full path contains this text (case-insensitive) are
	 *        returned, so a parent is returned only if its own path matches.
	 * @return One group per owner, the world's own first, then each level instance's, with the
	 *         paths sorted. Owners with no folders to return are left out.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TArray<FSceneFolderGroup> GetFolders(const FString& Name = TEXT(""));

	/**
	 * Returns descriptors for the actors in the specified outliner folder.
	 * @param FolderPath The folder path to query (e.g. "Lighting/Spotlights").
	 * @param bRecursive If true, also includes actors in sub-folders.
	 * @param LevelInstance The level instance that holds the folder. Leave unset for the world's own folders.
	 * @return The descriptors of the actors in the specified folder.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TArray<FActorDesc> GetActorsInFolder(
		const FString& FolderPath, bool bRecursive = false, const FActorDesc& LevelInstance = FActorDesc());

	/**
	 * Assigns an actor to the specified folder in the outliner.
	 *
	 * Creates the folder implicitly if it does not already exist. Pass an empty string to move
	 * the actor to the root of the outliner.
	 *
	 * @param Actor The actor to move.
	 * @param FolderPath The folder path to assign (e.g. "Lighting/Spotlights"). Pass an empty
	 *        string to move the actor to the root.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void SetActorFolder(AActor* Actor, const FString& FolderPath);

	/**
	 * Returns whether the actor is hidden in the editor viewport and outliner.
	 * @param Actor The actor to query.
	 * @return True if the actor is currently hidden in the editor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static bool IsActorHidden(AActor* Actor);

	/**
	 * Shows or hides the actor in the editor viewport and outliner.
	 *
	 * This is the same transient, editor-only visibility toggled by the outliner's eye icon; it
	 * does not affect gameplay visibility and does not dirty the level.
	 *
	 * @param Actor The actor to modify.
	 * @param bHidden True to hide the actor, false to unhide it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void SetActorHidden(AActor* Actor, bool bHidden);

	/**
	 * Renames a folder in the outliner. Applies to the world's own folders only.
	 *
	 * Updates the folder path for all actors in the folder and any sub-folders. For example,
	 * renaming "Lighting" to "Lights" also updates actors in "Lighting/Spotlights" to
	 * "Lights/Spotlights". If the new path already exists then the affected actors will be merged
	 * into it.
	 *
	 * @param OldPath The current folder path (e.g. "Lighting").
	 * @param NewPath The new folder path (e.g. "Lights").
	 * @return The number of actors whose folder path was updated.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static int32 RenameFolder(const FString& OldPath, const FString& NewPath);

	/**
	 * Deletes a folder from the outliner. Applies to the world's own folders only.
	 *
	 * Actors directly in the folder are moved to the parent folder. Sub-folders and their actors
	 * are preserved by re-rooting them under the parent. For example, deleting "Lighting" with a
	 * sub-folder "Lighting/Spotlights" leaves "Spotlights" intact under the parent.
	 *
	 * @param FolderPath The folder path to delete (e.g. "Lighting/Spotlights").
	 * @return The number of actors that were moved.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static int32 DeleteFolder(const FString& FolderPath);

	/**
	 * Traces a line through the world and returns the first blocking hit.
	 * @param Start The start point of the trace in world space.
	 * @param End The end point of the trace in world space.
	 * @param ActorsToIgnore If set, the trace passes through these actors.
	 * @param CollisionProfile If set, the trace collides as an object of this collision profile against simple collision.
	 *        The profile must have collision queries enabled. If unset, the trace uses the Visibility channel against complex collision.
	 * @return The hit actor, component, location, normal and distance from Start, or unset if nothing was hit.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TOptional<FTraceWorldHit> TraceWorld(const FVector& Start, const FVector& End, TOptional<TArray<AActor*>> ActorsToIgnore,
		TOptional<FString> CollisionProfile);

	/**
	 * Sweeps an upright capsule through the world and returns the first blocking hit.
	 * @param Start The center of the capsule at the start of the sweep in world space.
	 * @param End The center of the capsule at the end of the sweep in world space. With End equal to Start and a CollisionProfile,
	 *        the sweep tests whether the capsule fits at that point: a hit means it does not.
	 * @param Radius The radius of the capsule, greater than 0.
	 * @param HalfHeight The distance from the capsule's center to the tip of a cap, at least Radius. If unset, the sweep is a sphere.
	 * @param ActorsToIgnore If set, the sweep passes through these actors.
	 * @param CollisionProfile If set, the sweep collides as an object of this collision profile against simple collision.
	 *        The profile must have collision queries enabled. If unset, the sweep uses the Visibility channel against
	 *        complex collision, which is a hollow surface: a capsule wholly inside a mesh hits nothing.
	 * @return The hit actor, component, location, normal and distance from Start, or unset if nothing was hit.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TOptional<FTraceWorldHit> SweepWorld(const FVector& Start, const FVector& End, float Radius, TOptional<float> HalfHeight,
		TOptional<TArray<AActor*>> ActorsToIgnore, TOptional<FString> CollisionProfile);

	/**
	 * Merges multiple StaticMesh actors into a single mesh asset and actor.
	 * @param Actors The StaticMeshActors to merge. All must be in the same level.
	 * @param OutputPath Content path for the merged mesh asset (e.g. "/Game/Meshes/Merged").
	 * @param Name Label for the new merged actor. Defaults to the last segment of OutputPath.
	 * @param bDestroySourceActors If true, removes the source actors after merging.
	 * @return The merged StaticMeshActor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static AStaticMeshActor* MergeActors(
		const TArray<AStaticMeshActor*>& Actors, const FString& OutputPath,
		const FString& Name = TEXT(""), bool bDestroySourceActors = false);

	/**
	 * Creates a Level Instance actor in the scene referencing an existing level asset.
	 * @param LevelPath The content path to the level asset (e.g. "/Game/Maps/MyLevel").
	 * @param Name The label for the new Level Instance actor.
	 * @param Xform The transform for the new actor.
	 * @param Parent If set, the new actor will be a child of this actor.
	 * @return The created LevelInstance actor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static ULevelInstanceAsyncResult* CreateLevelInstance(
		const FString& LevelPath, const FString& Name, const FTransform& Xform, AActor* Parent = nullptr);

	/**
	 * Opens a level instance for editing.
	 *
	 * While in edit mode, scene tools that add and remove actors operate within the level
	 * instance's sub-level. Only one level instance can be in edit mode at a time. Commit the
	 * level instance when done to save or discard changes.
	 *
	 * @param LevelInstance The level instance actor to open for editing.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void EditLevelInstance(AActor* LevelInstance);

	/**
	 * Saves or discards edits to a level instance and exits edit mode.
	 * @param LevelInstance The level instance actor to commit.
	 * @param bDiscard If true, discards all changes without saving.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void CommitLevelInstance(AActor* LevelInstance, bool bDiscard = false);

	/**
	 * Loads a level instance's level, making its actors available as loaded actors.
	 * @param LevelInstance The level instance actor to load.
	 * @return Completes once the level has finished loading. Completes immediately if it already has.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static UAsyncFunctionResultVoid* LoadLevelInstance(AActor* LevelInstance);

	/**
	 * Unloads a level instance's level.
	 * @param LevelInstance The level instance actor to unload.
	 * @return Completes once the level has finished unloading.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static UAsyncFunctionResultVoid* UnloadLevelInstance(AActor* LevelInstance);

	/**
	 * Returns whether a level instance's level is loaded. Level instances created by other tools, or
	 * that came with a loaded level, finish loading some time after those tools return.
	 * @param LevelInstance The level instance actor to check.
	 * @return True if the level is loaded, so its actors are available as loaded actors.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static bool IsLevelInstanceLoaded(AActor* LevelInstance);

	/**
	 * Returns the level a level instance places, loaded or not, without loading it.
	 * @param LevelInstance The descriptor of the level instance, such as one FindActors returns.
	 * @return The long package name of its level. Raises if the actor is not a level instance or places no level.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static FString GetLevelInstanceLevel(const FActorDesc& LevelInstance);

	/**
	 * Returns the level instance that directly contains an actor, loaded or not.
	 * @param Actor The descriptor of the actor whose containing level instance to look up.
	 * @return The descriptor of the containing level instance. Raises if the actor is not inside
	 *         a level instance.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static FActorDesc GetParentLevelInstance(const FActorDesc& Actor);

	/**
	 * Returns the content path that identifies this actor on disk.
	 * @param Actor The actor whose path to look up.
	 * @return For an actor in a One File Per Actor (OFPA) level, the full object path within the
	 *         per-actor external package. For a regular actor, the containing level's package path.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static FString GetActorAssetPath(AActor* Actor);

	/**
	 * Returns a human-readable text diff between two scene asset packages, each expected to
	 * contain a single external actor.
	 * @param OldScenePath Content path to the old scene asset.
	 * @param NewScenePath Content path to the new scene asset.
	 * @return A line diff string. Empty when the scenes are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static FString Diff(const FString& OldScenePath, const FString& NewScenePath);

	/**
	 * Saves the actor to disk.
	 * @param Actor The actor to save.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void SaveActor(AActor* Actor);

	/**
	 * Saves the current level together with its unsaved external packages, such as One File Per Actor (OFPA) actors
	 * and entities stored as external files. The level must already have a path on disk.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void SaveCurrentLevel();

	/**
	 * Creates a new Data Layer asset in the content browser.
	 *
	 * A Data Layer asset is reusable across levels; assign it to actors in the current world by
	 * adding them to the data layer.
	 *
	 * @param AssetPath The content path for the new asset (e.g. "/Game/DataLayers/Audio").
	 * @param bIsRuntime If true, the layer affects runtime streaming (its actors can be loaded and
	 *        unloaded during play). If false, it is editor-only.
	 * @return The created Data Layer asset.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static UDataLayerAsset* CreateDataLayerAsset(const FString& AssetPath, bool bIsRuntime = true);

	/**
	 * Returns the data layer instances in the current world.
	 * @return The data layer instances, or an empty list when the world has none.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TArray<UDataLayerInstance*> GetDataLayers();

	/**
	 * Returns descriptors for the loaded actors assigned to a data layer.
	 * @param AssetPath The content path of the data layer asset (e.g. "/Game/DataLayers/Audio").
	 * @return The descriptors of the actors in the data layer.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "LevelToolset")
	static TArray<FActorDesc> GetActorsInDataLayer(const FString& AssetPath);

	/**
	 * Adds actors to a data layer, creating its instance in the current world if it has none yet.
	 * Actors already in the layer are left unchanged.
	 * @param Actors The actors to add.
	 * @param AssetPath The content path of the data layer asset (e.g. "/Game/DataLayers/Audio").
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void AddActorsToDataLayer(const TArray<AActor*>& Actors, const FString& AssetPath);

	/**
	 * Removes actors from a data layer. Actors not in the layer are left unchanged.
	 * @param Actors The actors to remove.
	 * @param AssetPath The content path of the data layer asset (e.g. "/Game/DataLayers/Audio").
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "LevelToolset")
	static void RemoveActorsFromDataLayer(const TArray<AActor*>& Actors, const FString& AssetPath);

private:
	static UDataLayerEditorSubsystem* Dls();
	static UEditorActorSubsystem* Eas();
	static UUnrealEditorSubsystem* Ues();
	static ULevelEditorSubsystem* Les();

	/** Returns true if PIE (Play In Editor) is currently active. */
	static bool IsPie();

	/** Raises a script error and returns true if PIE is active. */
	static bool ReportIfPlayInEditor();

	/** Returns the active world: the PIE world if PIE is running, otherwise the editor world. */
	static UWorld* GetActiveWorld();

	/** Loads the data layer asset at the given content path. Raises if it is missing or not a
	 *  data layer. */
	static UDataLayerAsset* ResolveDataLayerAsset(const FString& AssetPath);

	/** Returns the data layer instance for the asset in the current world. Raises if the asset
	 *  has no instance here. */
	static UDataLayerInstance* RequireDataLayerInstance(const FString& AssetPath);

	/** Returns the data layer instance for the asset in the current world, creating it from the
	 *  asset if it does not exist yet. */
	static UDataLayerInstance* ResolveOrCreateInstance(const FString& AssetPath);

	/** Returns the canonical object paths of the data layer assets a loaded actor belongs to. */
	static TSet<FString> ActorDataLayerPaths(AActor* Actor);

	/** Returns true if the actor has its own package (i.e. is a World Partition external actor). */
	static bool IsExternalActor(AActor* Actor);

	/** Raises if ActorClass is (a subclass of) a singleton-by-convention environmental actor and
	 *  an instance already exists in the current level. Returns false when it raised. */
	static bool RequireNoExistingSingleton(UClass* ActorClass);

	/** Shared spawn logic for AddToSceneFromClass/AddToSceneFromAsset. Exactly one of ActorClass/
	 *  SourceObject should be set. */
	static AActor* AddActor(
		const FString& Name, UClass* ActorClass, UObject* SourceObject, const FTransform& Transform,
		AActor* Parent, bool bAllowSingletonDuplicate);

	/** Traces through World, ignoring ActorsToIgnore, and returns the first blocking hit if any. A Radius of 0 traces a line,
	 *  and a null CollisionProfile traces the Visibility channel against complex collision. */
	static TOptional<FHitResult> TraceWorldInternal(
		UWorld* World, const FVector& Start, const FVector& End, const TArray<AActor*>& ActorsToIgnore,
		float Radius = 0.0f, float HalfHeight = 0.0f, const FString* CollisionProfile = nullptr);

	/** Returns the actor's folder path as a normalized string. Empty for actors at the outliner root. */
	static FString GetActorFolder(AActor* Actor);

	/** Returns true if ActorType is an interface class (e.g. LevelInstanceInterface). */
	static bool IsInterfaceClass(UClass* ActorType);

	/** Builds an FActorDesc for a loaded actor so it can be returned alongside descriptors for
	 *  unloaded actors. */
	static FActorDesc ActorToDesc(AActor* Actor);

	/** Returns descriptors for currently-loaded actors matching the criteria. */
	static TArray<FActorDesc> QueryLoadedActors(
		AActor* Root, const FString& Name, UClass* ActorType, const FString& Tag,
		const FBox& Bounds, const TArray<TEnumAsByte<EObjectTypeQuery>>& CollisionChannels,
		const FString& DataLayer);

	/** Returns descriptors for World Partition actors that are not currently loaded and match the
	 *  criteria. Empty for non-partitioned levels. */
	static TArray<FActorDesc> QueryUnloadedActors(
		const FString& Name, UClass* ActorType, const FBox& Bounds, const FString& DataLayer);

	/** Returns descriptors for the actors saved in a level, read from disk, that match the criteria. */
	static TArray<FActorDesc> QuerySavedLevelActors(
		const FString& LevelPackage, const FString& Name, UClass* ActorType, const FBox& Bounds, const FString& DataLayer);

	/** Returns the descriptors that match the criteria, the ones a descriptor can answer without a loaded actor. */
	static TArray<FActorDesc> FilterActorDescs(
		const TArray<FActorDesc>& Descs, const FString& Name, UClass* ActorType, const FBox& Bounds, const FString& DataLayer);

	/** Adjusts Actor's Z position so the bottom of its bounding box rests on the ground below it. */
	static bool SnapToGround(AActor* Actor);

	/** Loads Path and requires it to resolve to a single external actor (not a level/World).
	 *  Raises otherwise. */
	static AActor* LoadSceneActor(const FString& Path);

	friend class FLevelToolsetSpec;
};
