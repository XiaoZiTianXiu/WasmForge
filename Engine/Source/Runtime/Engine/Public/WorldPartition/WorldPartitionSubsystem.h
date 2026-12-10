// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorldPartitionStreamingSource.h"
#include "Subsystems/WorldSubsystem.h"
#include "WorldPartition/Filter/WorldPartitionActorFilter.h"
#include "WorldPartition/WorldPartitionActorContainerID.h"
#include "WorldPartition/WorldPartitionHandle.h"
#include "WorldPartition/HLOD/HLODStats.h"
#include "Streaming/StreamingWorldSubsystemInterface.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Math/Box.h"
#include "Misc/Guid.h"
#include "Templates/SubclassOf.h"
#include "WorldPartition/ErrorHandling/WorldPartitionCheckMessage.h"
#include "WorldPartition/WorldPartitionStreamingDescriptor.h"
#include "WorldPartitionSubsystem.generated.h"

class AWorldPartitionMiniMap;
class UGameInstance;
class ULevel;
class ULevelStreaming;
class UWorldPartition;
class UWorldPartitionRuntimeHash;
class UWorldPartitionRuntimeHashSet;
class URuntimePartition;
class UHLODLayer;
class AWorldPartitionHLOD;
class UActorDescContainer;
class UWorldPartitionLevelStreamingDynamic;
class FWorldPartitionActorDesc;
class FWorldPartitionDraw2DContext;

enum class EWorldPartitionRuntimeCellState : uint8;
enum class ELevelStreamingState : uint8;
enum class ELevelStreamingTargetState : uint8;

/**
 * Texture resolution a minimap build produces, from UWorldPartitionSubsystem::GetMiniMapResolution.
 * The build maps the whole minimap bounds onto the image, so a pixel spans Bounds.GetSize() / ImageSize world units on each axis, which is at least WorldUnitsPerPixel since the image size is rounded down.
 * Convert a location with (Location - Bounds.Min) * ImageSize / Bounds.GetSize(), not with WorldUnitsPerPixel, which overshoots by up to a pixel at the far edge.
 */
USTRUCT(BlueprintType)
struct FWorldPartitionMiniMapResolution
{
	GENERATED_BODY()

	/** Minimap texture width, in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = MiniMap)
	int32 ImageSizeX = 0;

	/** Minimap texture height, in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = MiniMap)
	int32 ImageSizeY = 0;

	/** Whole number of world units per pixel the build sizes the image with: the value set on the minimap actor, raised when the bounds don't divide evenly or the texture would exceed the maximum supported size. The image size is the bounds divided by it, rounded down; the texture then stretches over the whole bounds. */
	UPROPERTY(BlueprintReadOnly, Category = MiniMap)
	int32 WorldUnitsPerPixel = 0;
};

/**
 * Helper to compute streaming source velocity based on position history.
 */
struct FStreamingSourceVelocity
{
	FStreamingSourceVelocity(const FName& InSourceName);
	void Invalidate() { bIsValid = false; }
	bool IsValid() { return bIsValid; }
	FVector GetAverageVelocity(const FVector& NewPosition, double CurrentTime);

private:
	bool bIsValid;
	FName SourceName;
	double LastUpdateTime;
	FVector LastPosition;
	FVector AvgVelocity;
};

// Container for the different domains of loading range scales
struct FDynamicLoadingRangeScales
{
	// Increases linearly with time
	float LinearScale = 1.0f;
	// Square root of LinearScale
	float Scale2D = 1.0f;
	// Cubic root of LinearScale
	float Scale3D = 1.0f;
};

/**
 * UWorldPartitionSubsystem
 */

UCLASS(MinimalAPI)
class UWorldPartitionSubsystem : public UTickableWorldSubsystem, public IStreamingWorldSubsystemInterface
{
	GENERATED_BODY()

public:
	ENGINE_API UWorldPartitionSubsystem();

	//~ Begin USubsystem Interface.
	ENGINE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	ENGINE_API virtual void Deinitialize() override;
	//~ End USubsystem Interface.

	//~ Begin UWorldSubsystem Interface.
	ENGINE_API virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	ENGINE_API virtual void OnWorldComponentsUpdated(UWorld& World) override;
	//~ End UWorldSubsystem Interface.

	//~Begin IStreamingWorldSubsystemInterface
	ENGINE_API virtual void OnUpdateStreamingState() override;
	//~End IStreamingWorldSubsystemInterface

	//~ Begin FTickableGameObject
	ENGINE_API virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickableInEditor() const override { return true; }
	ENGINE_API virtual ETickableTickType GetTickableTickType() const override;
	ENGINE_API virtual TStatId GetStatId() const override;
	//~End FTickableGameObject

	UFUNCTION(BlueprintCallable, Category = Streaming)
	ENGINE_API bool IsStreamingCompleted(EWorldPartitionRuntimeCellState QueryState, const TArray<FWorldPartitionStreamingQuerySource>& QuerySources, bool bExactState) const;

	/** Returns true if world partition is done streaming levels, adding them to the world or removing them from the world. */
	UFUNCTION(BlueprintCallable, Category = Streaming)
	ENGINE_API bool IsAllStreamingCompleted();

	/** Returns whether streaming is enabled for the world of this subsystem, or false when that world isn't partitioned. */
	UFUNCTION(BlueprintCallable, Category = Streaming)
	ENGINE_API bool IsStreamingEnabled() const;

#if WITH_EDITOR
	/**
	 * Enables or disables streaming for the world of this subsystem, which must be an editor world, outside Play In Editor.
	 * When disabled, every actor of the world is always loaded.
	 * Returns false when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = Streaming, meta = (DevelopmentOnly))
	ENGINE_API bool SetStreamingEnabled(bool bEnabled);
#endif

	/*
	 * Returns true if world partition is done streaming levels, adding them to the world or removing them from the world. 
	 * When provided, the test is reduced to streaming levels affected by the optional streaming source provider.
	 */
	ENGINE_API bool IsStreamingCompleted(const IWorldPartitionStreamingSourceProvider* InStreamingSourceProvider = nullptr) const;

	ENGINE_API void DumpStreamingSources(FOutputDevice& OutputDevice) const;
	ENGINE_API void DumpWorldPartitions(FOutputDevice& OutputDevice) const;

	ENGINE_API TSet<IWorldPartitionStreamingSourceProvider*> GetStreamingSourceProviders() const;
	ENGINE_API void RegisterStreamingSourceProvider(IWorldPartitionStreamingSourceProvider* StreamingSource);
	ENGINE_API bool IsStreamingSourceProviderRegistered(IWorldPartitionStreamingSourceProvider* StreamingSource) const;
	ENGINE_API bool UnregisterStreamingSourceProvider(IWorldPartitionStreamingSourceProvider* StreamingSource);

	DECLARE_DELEGATE_RetVal_OneParam(bool, FWorldPartitionStreamingSourceProviderFilter, const IWorldPartitionStreamingSourceProvider*);
	FWorldPartitionStreamingSourceProviderFilter& OnIsStreamingSourceProviderFiltered() { return IsStreamingSourceProviderFiltered; }

	DECLARE_MULTICAST_DELEGATE(FWorldPartitionStreamingStateUpdated);
	FWorldPartitionStreamingStateUpdated& OnStreamingStateUpdated() { return StreamingStateUpdated; }

	static ENGINE_API TMulticastDelegate<void(UWorldPartitionSubsystem*, UWorld*)> OnWorldPartitionSubsystemInitialized;
	static ENGINE_API TMulticastDelegate<void(UWorldPartitionSubsystem*, UWorld*)> OnWorldPartitionSubsystemDeinitialized;

	ENGINE_API void ForEachWorldPartition(TFunctionRef<bool(UWorldPartition*)> Func);

#if !UE_BUILD_SHIPPING
	static ENGINE_API void SetOverrideLoadingRange(FName Name, int32 LoadingRange);
	static ENGINE_API bool GetOverrideLoadingRange(FName Name, int32& LoadingRange);
	static ENGINE_API uint32 GetOverriddenLoadingRangesEpoch();
#endif

#if WITH_EDITOR
	ENGINE_API FWorldPartitionActorFilter GetWorldPartitionActorFilter(const FString& InWorldPackage, EWorldPartitionActorFilterType InFilterTypes = EWorldPartitionActorFilterType::Loading) const;
	ENGINE_API TMap<FActorContainerID, TSet<FGuid>> GetFilteredActorsPerContainer(const FActorContainerID& InContainerID, const FString& InWorldPackage, const FWorldPartitionActorFilter& InActorFilter, EWorldPartitionActorFilterType InFilterTypes = EWorldPartitionActorFilterType::Loading);

	static ENGINE_API bool IsRunningConvertWorldPartitionCommandlet();

	/**
	 * Returns the runtime hash of the world of this subsystem, or None when that world isn't partitioned.
	 * Its editable properties, such as the grids of a spatial hash, can be changed through editor properties.
	 * Treat the runtime partitions array of a WorldPartitionRuntimeHashSet as read-only, and change runtime partitions through this subsystem.
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API UWorldPartitionRuntimeHash* GetRuntimeHash() const;

	/**
	 * Converts the runtime hash of the world of this subsystem to another class, such as WorldPartitionRuntimeHashSet or WorldPartitionRuntimeSpatialHash, keeping what the conversion supports.
	 * The world must be an editor world, outside Play In Editor. Undoable.
	 * Returns false when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API bool SetRuntimeHashClass(TSubclassOf<UWorldPartitionRuntimeHash> RuntimeHashClass);

	/** Returns the runtime partition names of the world of this subsystem, in declaration order. The runtime hash must be a WorldPartitionRuntimeHashSet. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API TArray<FName> GetRuntimePartitionNames() const;

	/**
	 * Returns the main partition of a runtime partition of the world of this subsystem. Edits to its editor properties also update its HLOD partitions.
	 * The runtime hash must be a WorldPartitionRuntimeHashSet, and the runtime partition must exist.
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API URuntimePartition* GetRuntimePartition(FName Name) const;

	/**
	 * Adds a runtime partition to the world of this subsystem and returns its main partition, created with default values, without the default HLOD setups that a new world's main partition gets.
	 * The world must be an editor world, outside Play In Editor, and its runtime hash a WorldPartitionRuntimeHashSet. Undoable.
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API URuntimePartition* AddRuntimePartition(FName Name, TSubclassOf<URuntimePartition> PartitionClass);

	/**
	 * Removes a runtime partition from the world of this subsystem; the last one can't be removed.
	 * Actors still assigned to it are reported as invalid runtime grid errors, and stream with the default (first) partition until reassigned.
	 * The world must be an editor world, outside Play In Editor, and its runtime hash a WorldPartitionRuntimeHashSet. Undoable.
	 * Returns false when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API bool RemoveRuntimePartition(FName Name);

	/**
	 * Renames a runtime partition of the world of this subsystem. HLODs must be rebuilt.
	 * Actors still assigned to the old name are reported as invalid runtime grid errors, and stream with the default (first) partition until reassigned.
	 * The world must be an editor world, outside Play In Editor, and its runtime hash a WorldPartitionRuntimeHashSet. Undoable.
	 * Returns false when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API bool RenameRuntimePartition(FName Name, FName NewName);

	/**
	 * Returns the HLOD setup names of a runtime partition of the world of this subsystem, in hierarchy order.
	 * The non-spatially loaded setup, when present, is last and named None. The runtime hash must be a WorldPartitionRuntimeHashSet, and the runtime partition must exist.
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API TArray<FName> GetHLODSetupNames(FName PartitionName) const;

	/**
	 * Returns the partition of an HLOD setup of a runtime partition of the world of this subsystem, or None when that setup has none.
	 * Its settings, such as cell size and loading range, can be changed through editor properties.
	 * The runtime hash must be a WorldPartitionRuntimeHashSet, and the HLOD setup must exist.
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API URuntimePartition* GetHLODSetupPartition(FName PartitionName, FName SetupName) const;

	/** Returns the HLOD layers assigned to an HLOD setup of a runtime partition of the world of this subsystem. The runtime hash must be a WorldPartitionRuntimeHashSet, and the HLOD setup must exist. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API TArray<UHLODLayer*> GetHLODSetupLayers(FName PartitionName, FName SetupName) const;

	/**
	 * Adds a spatially loaded HLOD setup without HLOD layers to a runtime partition of the world of this subsystem, after its existing spatially loaded setups.
	 * Its partition is derived from the previous level, such as twice its cell size. The runtime partition must support HLODs.
	 * The world must be an editor world, outside Play In Editor, and its runtime hash a WorldPartitionRuntimeHashSet. Undoable.
	 * Returns false when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API bool AddHLODSetup(FName PartitionName, FName SetupName);

	/**
	 * Removes a spatially loaded HLOD setup from a runtime partition of the world of this subsystem, which leaves its HLOD layers unassigned; the non-spatially loaded setup (None) can't be removed.
	 * The world must be an editor world, outside Play In Editor, and its runtime hash a WorldPartitionRuntimeHashSet. Undoable.
	 * Returns false when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API bool RemoveHLODSetup(FName PartitionName, FName SetupName);

	/**
	 * Assigns HLOD layers to an HLOD setup of a runtime partition of the world of this subsystem, removing them from the other setups of that partition.
	 * None entries and duplicates are ignored, and an empty array leaves the setup without layers.
	 * The world must be an editor world, outside Play In Editor, and its runtime hash a WorldPartitionRuntimeHashSet. Undoable.
	 * Returns false when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Runtime Hash", meta = (DevelopmentOnly))
	ENGINE_API bool SetHLODSetupLayers(FName PartitionName, FName SetupName, const TArray<UHLODLayer*>& HLODLayers);

	/**
	 * Builds HLOD actors of the world of this subsystem, as the Build HLOD button of their details panel does, with a cancelable progress dialog.
	 * Doesn't save them. Returns how many were updated; up to date actors aren't rebuilt unless forced, and canceling stops early.
	 * Like the button, it requires every actor to have source actors, which the HLOD actors created by an HLOD build have.
	 * The world must be an editor world, not a Play In Editor world, but it can be built while Play In Editor runs.
	 * Returns -1 when refused, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "HLOD", meta = (DevelopmentOnly))
	ENGINE_API int32 BuildHLODActors(const TArray<AWorldPartitionHLOD*>& HLODActors, bool bForceBuild = false);

	/**
	 * Sets up and builds the HLODs of a world in an external process, as the Build HLODs menu does.
	 * The world is unloaded and reopened, so references to it, its actors and its subsystems become invalid, which is why this function is static and not exposed to Blueprints.
	 * Every modified package must be saved first.
	 * When a layer is given, only the HLODs of the layers with its asset name are built, but every layer is still set up; a new world uses its own copies of the default layers, named after it.
	 * Forcing rebuilds up to date HLODs.
	 * The world must be a partitioned editor world, outside Play In Editor.
	 * Returns false when refused or when the build fails, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName = "BuildHlods"), Category = "HLOD")
	static ENGINE_API bool BuildHLODs(UWorld* World, UHLODLayer* HLODLayer = nullptr, bool bForceBuild = false);

	/**
	 * Deletes every HLOD of a world in an external process, as the Delete HLODs option of the Build HLODs menu does.
	 * The world is unloaded and reopened, so references to it, its actors and its subsystems become invalid, which is why this function is static and not exposed to Blueprints.
	 * Every modified package must be saved first.
	 * The world must be a partitioned editor world, outside Play In Editor.
	 * Returns false when refused or when the deletion fails, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName = "DeleteHlods"), Category = "HLOD")
	static ENGINE_API bool DeleteHLODs(UWorld* World);

	/**
	 * Returns the build statistics of every HLOD actor of the world of this subsystem, from their descriptors, without loading them.
	 * Descriptors come from saved actors, so HLOD actors created since the last save aren't listed yet. The world must be partitioned.
	 */
	UFUNCTION(BlueprintCallable, Category = "HLOD", meta = (DevelopmentOnly))
	ENGINE_API TArray<FWorldPartitionHLODStatsEntry> GetHLODStats() const;


	/**
	 * Returns the minimap actor of the persistent level of the world of this subsystem, which must be a partitioned editor world.
	 * A partitioned world gets one when its World Partition is created, so the actor is only missing when it was deleted.
	 * Minimap settings (world units per pixel, builder cell size, capture source, data layer filters) are properties of that actor.
	 * @param bCreateIfMissing	Spawn the minimap actor in the persistent level when the world has none, which dirties that level. Undoable, and refused during Play In Editor like every other setup change.
	 * @return The minimap actor, or None when the world has no minimap actor and none was requested.
	 */
	UFUNCTION(BlueprintCallable, Category = "MiniMap", meta = (DevelopmentOnly))
	ENGINE_API AWorldPartitionMiniMap* GetMiniMap(bool bCreateIfMissing = false);

	/**
	 * Returns the world bounds the minimap build would capture: the union of the WorldPartitionMiniMapVolume actors, or the runtime world bounds when the world has no minimap volume.
	 * The world of this subsystem must have a minimap actor.
	 */
	UFUNCTION(BlueprintCallable, Category = "MiniMap", meta = (DevelopmentOnly))
	ENGINE_API FBox GetMiniMapWorldBounds() const;

	/**
	 * Returns the texture resolution the minimap build would produce from the minimap settings and bounds of the world of this subsystem, which must have a minimap actor.
	 * Raises when the minimap actor's world units per pixel isn't positive, or when the bounds are smaller than one pixel.
	 */
	UFUNCTION(BlueprintCallable, Category = "MiniMap", meta = (DevelopmentOnly))
	ENGINE_API FWorldPartitionMiniMapResolution GetMiniMapResolution() const;

	/**
	 * Builds the minimap of a world in an external process, as the Build World Partition Editor Minimap menu does, without its prompts:
	 * the map is unloaded, WorldPartitionMiniMapBuilder runs and saves the minimap, then the map is reopened. Blocks until the build completes.
	 * The world is unloaded and reopened, so references to it, its actors and its subsystems become invalid, which is why this function is static and not exposed to Blueprints.
	 * Every modified package must be saved first; nothing is saved on the caller's behalf.
	 * The world must be the partitioned world open in the editor, outside Play In Editor, with a minimap actor whose settings and bounds give a texture (see GetMiniMapResolution) and whose builder cell size is positive.
	 * Returns false when refused or when the build fails, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "MiniMap")
	static ENGINE_API bool BuildMiniMap(UWorld* World);

	/**
	 * Returns the World Partition problems of the world of this subsystem: those the World Partition validation of Map Check reports, including unsaved actors and edits,
	 * then those the Repair Errors button of the Scene Outliner repairs (see RepairErrors). Content bundle checks aren't included.
	 * Actors reported as needing a resave are fixed by loading, saving and unloading them: LoadActors of WorldPartitionBlueprintLibrary, SavePackages of EditorLoadingAndSavingUtils with bOnlyDirty false, then UnloadActors.
	 * Works on opened levels and on levels loaded as assets, not on game worlds such as the Play In Editor world; the world must be partitioned and its World Partition initialized.
	 */
	UFUNCTION(BlueprintCallable, Category = "Validation", meta = (DevelopmentOnly))
	ENGINE_API TArray<FWorldPartitionCheckMessage> CheckForErrors() const;

	/**
	 * Repairs the problems CheckForErrors reports as NotUsingExternalActors, WorldDataLayersNotSaved and InvalidActorFile, as the Repair Errors button of the Scene Outliner does:
	 * saves the world and its data layers when they were never saved, deletes the invalid actor files (in source control too), and moves the actors saved in the level file into their own files, without saving them.
	 * Can't be undone, and clears the undo history when actors are moved. Saves without the checkout dialog of the button, as EditorLoadingAndSavingUtils.SavePackages does.
	 * The world must be a partitioned editor world, outside Play In Editor. Does nothing when there is nothing to repair.
	 * Returns false when refused, or when CheckForErrors still reports one of these problems or an invalid actor file still exists after the repair, after reporting why (Python raises a RuntimeError instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Validation", meta = (DevelopmentOnly))
	ENGINE_API bool RepairErrors();

	/**
	 * Returns the streaming descriptor a cook of the world of this subsystem would generate, without cooking, as the wp.editor.GenerateStreamingDescriptor command does.
	 * Like a cook, only saved actors are placed, so save first. Always loaded actors of the world itself stay in the persistent level, outside any cell; those of level instances are in an always loaded cell.
	 * Can take a while on large worlds.
	 * Memory cost isn't estimated; tools can estimate it from the packages of the cells' actors.
	 * Not available once streaming is generated for the world, as it is for the Play In Editor world and for the editor world while playing.
	 */
	UFUNCTION(BlueprintCallable, Category = Streaming, meta = (DevelopmentOnly))
	ENGINE_API FWorldPartitionStreamingDescriptor GenerateStreamingDescriptor();

	// When enabled, returns a linear loading range scaling ramp to boost initial PIE availability, at the cost of popping. When disabled, the values are 1.f
	const FDynamicLoadingRangeScales& GetDynamicLoadingRangeScales() const { return LoadingRangeScales; }

	TSet<FWorldPartitionHandle> SelectedActorHandles;

private:
	ENGINE_API FWorldPartitionActorFilter GetWorldPartitionActorFilterInternal(const FString& InWorldPackage, EWorldPartitionActorFilterType InFilterTypes, TSet<FString>& InOutVisitedPackageStack) const;

	/** Returns the World Partition of the world of this subsystem, or nullptr with the reason when that world isn't partitioned. */
	UWorldPartition* GetWorldPartitionWithReason(FText& OutReason) const;

	/** Returns the runtime hash of the world of this subsystem as a runtime hash set, or nullptr with the reason when it isn't one. */
	UWorldPartitionRuntimeHashSet* GetRuntimeHashSetWithReason(FText& OutReason) const;

	/** Returns whether the HLODs of a world can be built or deleted: a partitioned editor world, outside Play In Editor, with the reason when they can't. */
	static bool CanBuildHLODs(const UWorld* InWorld, FText& OutReason);

	/** Runs the HLODs builder commandlet on a world without dialogs, which unloads and reopens it. Reports failures to the calling script and returns false. */
	static bool RunHLODsBuilder(UWorld* InWorld, const FString& InExtraArgs, const FText& InOperationDescription);


	/** Returns whether a world carries a World Partition minimap: a partitioned editor world. Null, a game, Play In Editor or inactive world, or an unpartitioned one, fails with the reason. */
	static bool IsMiniMapWorld(const UWorld* World, FText& OutReason);

	/** Returns whether a world is the one open in the editor, which a build can unload and reopen; any other world fails with the reason. */
	static bool IsOpenEditorWorld(const UWorld* World, FText& OutReason);

	/** Returns the minimap actor of the world of this subsystem, or nullptr: with the reason when the world isn't a minimap world, without one when the actor is merely missing. */
	AWorldPartitionMiniMap* FindMiniMapWithReason(FText& OutReason) const;

	/** Computes the resolution of a minimap actor, or fails with the reason when its settings and bounds leave an axis without a pixel, which the resolution formula and the build divide by. */
	static bool TryGetMiniMapResolution(const AWorldPartitionMiniMap& MiniMap, FWorldPartitionMiniMapResolution& OutResolution, FText& OutReason);
#endif

protected:
	//~ Begin USubsystem Interface.
	ENGINE_API virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	//~ End USubsystem Interface.

private:
#if !UE_BUILD_SHIPPING
	static TMap<FName, int32> OverriddenLoadingRanges;
	static uint32 OverriddenLoadingRangesEpoch;
	static class FAutoConsoleCommand OverrideLoadingRangeCommand;
#endif

	// Streaming Sources
	void UpdateStreamingSources();
	ENGINE_API void GetStreamingSources(const UWorldPartition* InWorldPartition, TArray<FWorldPartitionStreamingSource>& OutStreamingSources) const;
	ENGINE_API void UpdateStreamingSourcesVelocity(const UWorldPartition* InWorldPartition, TArray<FWorldPartitionStreamingSource>& InOutStreamingSources) const;
	uint32 GetStreamingSourcesHash() const { return StreamingSourcesHash; }

#if WITH_EDITOR
	void OnStartGameInstance(UGameInstance* GameInstance);
#endif // WITH_EDITOR
	void OnWorldPartitionInitialized(UWorldPartition* InWorldPartition);
	void OnWorldPartitionUninitialized(UWorldPartition* InWorldPartition);
	void OnLevelStreamingStateChanged(UWorld* InWorld, const ULevelStreaming* InStreamingLevel, ULevel* LevelIfLoaded, ELevelStreamingState PreviousState, ELevelStreamingState NewState);
	void OnLevelStreamingTargetStateChanged(UWorld* InWorld, const ULevelStreaming* InStreamingLevel, ULevel* InLevelIfLoaded, ELevelStreamingState InCurrentState, ELevelStreamingTargetState InPrevTarget, ELevelStreamingTargetState InNewTarget);
	void OnLevelBeginMakingVisible(UWorld* InWorld, const ULevelStreaming* InStreamingLevel, ULevel* InLoadedLevel);
	void OnLevelBeginMakingInvisible(UWorld* InWorld, const ULevelStreaming* InStreamingLevel, ULevel* InLoadedLevel);
	void UpdateLoadingAndPendingLoadStreamingLevels(const ULevelStreaming* InStreamingLevel);
	bool IncrementalUpdateStreamingState();
	
	// Server information
	uint32 GetServerClientsVisibleLevelsHash() const { return ServerClientsVisibleLevelsHash; }
	void UpdateServerClientsVisibleLevelNames();

	static ENGINE_API void UpdateStreamingStateInternal(const UWorld* InWorld, UWorldPartition* InWorldPartition = nullptr);
	static bool IsServer(const UWorld* InWorld);

	ENGINE_API bool HasAnyWorldPartitionServerStreamingEnabled() const;
	ENGINE_API bool HasUninitializationPendingStreamingLevels(const UWorldPartition* InWorldPartition) const;

	ENGINE_API UWorldPartition* GetWorldPartition();
	ENGINE_API const UWorldPartition* GetWorldPartition() const;
	ENGINE_API bool CanDebugDraw() const;
	ENGINE_API void Draw(class UCanvas* Canvas, class APlayerController* PC);
	ENGINE_API void DrawStreamingStatusLegend(class UCanvas* Canvas, FVector2D& Offset, const UWorldPartition* InWorldPartition);
	friend class UWorldPartition;
	friend class UWorldPartitionStreamingPolicy;

#if WITH_EDITOR
	// If enabled, compute a linear loading range scaling ramp to boost initial PIE availability, at the cost of popping.
	void InitDynamicLoadingRangeScale();
	void UpdateDynamicLoadingRangeScale();

	float DynamicLoadingRangeScaleStartTime = -1.0f;
	FDynamicLoadingRangeScales LoadingRangeScales{1.f};
#endif // WITH_EDITOR

	// Registered world partitions & incremental update
	TArray<TObjectPtr<UWorldPartition>> RegisteredWorldPartitions;
	TSet<TObjectPtr<UWorldPartition>> IncrementalUpdateWorldPartitions;
	TSet<TObjectPtr<UWorldPartition>> IncrementalUpdateWorldPartitionsPendingAdd;

	// Streaming Sources
	TSet<IWorldPartitionStreamingSourceProvider*> StreamingSourceProviders;
	FWorldPartitionStreamingSourceProviderFilter IsStreamingSourceProviderFiltered;
	FWorldPartitionStreamingStateUpdated StreamingStateUpdated;
	TArray<FWorldPartitionStreamingSource> StreamingSources;
	TMap<FName, FStreamingSourceVelocity> StreamingSourcesVelocity;
	uint32 StreamingSourcesHash;

	// Server information
	int32 NumWorldPartitionServerStreamingEnabled;
	TSet<FName> ServerClientsVisibleLevelNames;
	uint32 ServerClientsVisibleLevelsHash;

	// Debug draw
	TArray<FWorldPartitionDraw2DContext> WorldPartitionsDraw2DContext;
	FDelegateHandle	DrawHandle;

	// GC backup values
	int32 LevelStreamingContinuouslyIncrementalGCWhileLevelsPendingPurge;
	int32 LevelStreamingContinuouslyIncrementalGCWhileActorsPendingPurge;
	int32 LevelStreamingForceGCAfterLevelStreamedOut;

	// Tracks streaming levels of uninitialized world partition used to delay next initialization until they're done being removed
	TMap<FSoftObjectPath, TSet<TWeakObjectPtr<UWorldPartitionLevelStreamingDynamic>>> WorldPartitionUninitializationPendingStreamingLevels;

	// Tracks world partition loading and pending loads
	TSet<TWeakObjectPtr<const ULevelStreaming>> WorldPartitionLoadingAndPendingLoadStreamingLevels;

	bool bHasBegunPlay = false;

#if WITH_EDITOR
	bool bIsRunningConvertWorldPartitionCommandlet;
#endif
};
