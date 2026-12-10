// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterConfigurationTypes_Media.h"
#include "DisplayClusterConfiguratorScriptTypes.h"

class AActor;
class IDisplayClusterModularFeatureMediaInitializer;
class UDisplayClusterBlueprint;
class UDisplayClusterConfigurationClusterNode;
class UDisplayClusterConfigurationData;
class UDisplayClusterICVFXCameraComponent;
enum class EMediaStreamPropagationType : uint8;
struct FMediaObjectOwnerInfo;

/**
 * Non-Slate media helpers shared by the "Configure Tiles" dialog, the media details customizations and
 * UDisplayClusterConfiguratorEditorSubsystem. None of them opens a transaction: callers own the transaction and Modify().
 */
namespace UE::DisplayClusterConfigurator::MediaTiles
{
	/** The media initializers (modular features) registered now. */
	DISPLAYCLUSTERCONFIGURATOR_API TArray<IDisplayClusterModularFeatureMediaInitializer*> GetMediaInitializers();

	/** The first registered initializer that supports MediaObject (a UMediaSource or UMediaOutput), or null. */
	DISPLAYCLUSTERCONFIGURATOR_API IDisplayClusterModularFeatureMediaInitializer* FindMediaInitializer(const UObject* MediaObject);

	/** The propagation types of the first initializer that accepts the pair. Either object may be a class default object. */
	DISPLAYCLUSTERCONFIGURATOR_API bool GetMediaPropagationTypes(const UObject* MediaSource, const UObject* MediaOutput, EMediaStreamPropagationType& OutPropagationTypes);

	/** Value of the nDisplay.Media.MediaAutoInitialization console variable. */
	DISPLAYCLUSTERCONFIGURATOR_API bool IsMediaAutoInitializationEnabled();

	/** Names of the ICVFX camera components of an actor (a placed stage or the config editor's preview actor). */
	DISPLAYCLUSTERCONFIGURATOR_API TArray<FString> GetICVFXCameraNames(const AActor* Actor);

	/** SCS variable names of the ICVFX camera components of an nDisplay asset (the component names on its stages). */
	DISPLAYCLUSTERCONFIGURATOR_API TArray<FString> GetICVFXCameraNames(const UDisplayClusterBlueprint* Blueprint);

	/** The ICVFX camera component template of an nDisplay asset with the SCS variable name CameraName, or null. */
	DISPLAYCLUSTERCONFIGURATOR_API UDisplayClusterICVFXCameraComponent* FindICVFXCameraTemplate(const UDisplayClusterBlueprint* Blueprint, const FString& CameraName);

	/**
	 * Fills the owner info that media initializers use to derive stream addresses, ports or shared memory names.
	 * Owner is the object holding the media: an ICVFX camera component, a viewport or a cluster node config object.
	 * ICVFXCameraNames are the camera component names of the stage or asset the camera belongs to; a camera's unique
	 * index is its position in that list sorted by name, case-insensitively. Returns false for other owners.
	 */
	DISPLAYCLUSTERCONFIGURATOR_API bool GetOwnerInfo(const UObject* Owner, const TArray<FString>& ICVFXCameraNames, FMediaObjectOwnerInfo& OutOwnerInfo);

	/**
	 * Runs Initializer (or, if null, the first initializer that supports MediaObject) on MediaObject, for the tile at
	 * *Tile or for full frame when Tile is null. Returns false if no initializer supports it.
	 */
	DISPLAYCLUSTERCONFIGURATOR_API bool InitializeMediaObject(UObject* MediaObject, const FMediaObjectOwnerInfo& OwnerInfo, const FIntPoint* Tile, IDisplayClusterModularFeatureMediaInitializer* Initializer = nullptr);

	/**
	 * Initializes every media object of the asset (node backbuffer, viewport and ICVFX camera media, and the seamless bloom
	 * maps' media, held by the asset's config or by an ICVFX camera), or only those held by OnlyOwner when set, and only
	 * tile media when bTilesOnly, calling Modify() on each one first. Returns how many were initialized: 0 when the
	 * nDisplay.Media.MediaAutoInitialization console variable is off, or when no initializer supports them.
	 */
	DISPLAYCLUSTERCONFIGURATOR_API int32 InitializeMediaObjects(UDisplayClusterBlueprint* Blueprint, const UObject* OnlyOwner = nullptr, bool bTilesOnly = false);

	/** How tiles reach their receivers; decides the tile group layout. */
	enum class EDistribution : uint8
	{
		/** One sender per tile on any host, received by any node (e.g. Rivermax). */
		Multicast,
		/** Every host with media sends and receives its own set of tiles (e.g. shared memory). */
		LocalMulticast
	};

	/** Sender node ids per tile. */
	using FTileSenders = TMap<FIntPoint, TSet<FString>>;

	/**
	 * The dialog's default tile-to-sender mapping. Multicast: tile N (row by row) gets Senders[N]. LocalMulticast: per
	 * host, the host's senders in alphabetical order get tiles 0, 1, ... When bAssignEveryTile, senders are reused round
	 * robin until every tile has one; otherwise extra tiles stay without a sender (the dialog lets the user assign them).
	 */
	DISPLAYCLUSTERCONFIGURATOR_API FTileSenders MakeDefaultTileSenders(const UDisplayClusterConfigurationData& ConfigData, const FIntPoint& Layout, const TArray<FString>& Senders, EDistribution Distribution, bool bAssignEveryTile);

	/**
	 * Builds the ICVFX tiled input and output groups for Layout, without media objects (see CreateTileMediaObjects).
	 * Every receiver gets its own input group without the tiles it sends (nDisplay doesn't allow loopback); every tile
	 * gets an output group per host (LocalMulticast) or one in total (Multicast). With bWithInputs false, no input
	 * group is built. Problems that leave tiles unsent or unreceived are added to OutErrors, the rest to OutWarnings.
	 */
	DISPLAYCLUSTERCONFIGURATOR_API void BuildICVFXTileGroups(const UDisplayClusterConfigurationData& ConfigData, const FIntPoint& Layout, EDistribution Distribution,
		const TSet<FString>& Receivers, const FTileSenders& TileSenders, bool bWithInputs,
		TArray<FDisplayClusterConfigurationMediaTiledInputGroup>& OutInputGroups, TArray<FDisplayClusterConfigurationMediaTiledOutputGroup>& OutOutputGroups,
		TArray<FString>& OutErrors, TArray<FString>& OutWarnings);

	/** Creates a media source of InputClass and a media output of OutputClass, owned by Owner, for every tile of the groups. */
	DISPLAYCLUSTERCONFIGURATOR_API void CreateTileMediaObjects(UObject* Owner, UClass* InputClass, UClass* OutputClass,
		TArray<FDisplayClusterConfigurationMediaTiledInputGroup>& InOutInputGroups, TArray<FDisplayClusterConfigurationMediaTiledOutputGroup>& InOutOutputGroups);

	/** A validated FDisplayClusterMediaTileSetup, ready for ApplyTileLayout. */
	struct FTileLayoutPlan
	{
		/** The object that holds the media: Node or Camera. */
		UObject* Owner = nullptr;

		/** Target of NodeBackbuffer setups, from the asset's config. */
		UDisplayClusterConfigurationClusterNode* Node = nullptr;

		/** Target of ICVFXCamera setups: the component template in the asset's SCS. */
		UDisplayClusterICVFXCameraComponent* Camera = nullptr;

		FIntPoint Layout = FIntPoint(1, 1);
		UClass* OutputClass = nullptr;
		UClass* InputClass = nullptr;

		/** ICVFX only: groups without media objects. */
		TArray<FDisplayClusterConfigurationMediaTiledInputGroup> InputGroups;
		TArray<FDisplayClusterConfigurationMediaTiledOutputGroup> OutputGroups;
	};

	/** Validates Setup against the asset and resolves it into OutPlan without changing anything. On failure OutError says why. */
	DISPLAYCLUSTERCONFIGURATOR_API bool PlanTileLayout(UDisplayClusterBlueprint* Blueprint, const FDisplayClusterMediaTileSetup& Setup, FTileLayoutPlan& OutPlan, FString& OutError);

	/**
	 * Writes a plan into the target's media settings: enables media (and, for cameras, tiled split), sets the layout and
	 * replaces the tiles with new media objects. The caller has called Modify() on Plan.Owner inside a transaction.
	 */
	DISPLAYCLUSTERCONFIGURATOR_API void ApplyTileLayout(FTileLayoutPlan& Plan);
}
