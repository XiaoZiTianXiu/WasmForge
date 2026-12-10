// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"

class ADisplayClusterRootActor;
class UDisplayClusterBlueprint;
class UDisplayClusterConfigurationCluster;
class UDisplayClusterConfigurationViewport;

/**
 * Keeps references to cluster nodes and viewports valid when they are renamed or removed. References are the id lists
 * that name cluster items:
 * - FDisplayClusterConfigurationClusterItemReferenceList properties, by their ClusterItemType metadata (failover lists,
 *   media node lists, ICVFX hidden viewports);
 * - ApplyPostProcessToObjects of per-node and per-viewport color grading;
 * - ApplyOCIOToObjects of per-node and per-viewport OCIO profiles, by the ConfigurationMode metadata of their array;
 * - the Viewports and Nodes lists of the auto-exposure metering and exclude settings.
 * The primary node id is not a reference list; UE::DisplayClusterConfiguratorClusterUtils maintains it.
 * An ICVFX camera component a child Blueprint inherits without overriding it is overridden in the child when its
 * inherited template references the id, as editing it in the Blueprint editor does; the parent asset is not changed.
 */
namespace UE::DisplayClusterConfiguratorReferenceFixup
{
	/** The kind of cluster item an id names. */
	enum class EItemType : uint8
	{
		ClusterNode,
		Viewport
	};

	/**
	 * Renames (NewId set) or removes (NewId unset) every reference to Id in Root and in the config objects Root owns.
	 * Ids compare case-insensitively, as the cluster maps do. Calls Modify() on each object before changing it.
	 * Returns whether anything changed.
	 */
	bool FixupObject(UObject* Root, EItemType Type, const FString& Id, const TOptional<FString>& NewId);

	/**
	 * FixupObject on the asset's config and on every ICVFX camera component template of the asset (SCS and inherited
	 * overrides). Inherited cameras whose templates reference the id get an override in this asset first.
	 */
	bool FixupBlueprint(UDisplayClusterBlueprint* Blueprint, EItemType Type, const FString& Id, const TOptional<FString>& NewId);

	/** FixupObject on a placed stage's config and on its ICVFX camera components. */
	bool FixupStage(ADisplayClusterRootActor* RootActor, EItemType Type, const FString& Id, const TOptional<FString>& NewId);

	/**
	 * FixupBlueprint on the asset that ConfigObject belongs to, if ConfigObject is part of an asset's config (the CDO's
	 * config). Does nothing for placed stages' configs and for objects outside a config (e.g. dialog templates).
	 */
	bool FixupAssetOf(UObject* ConfigObject, EItemType Type, const FString& Id, const TOptional<FString>& NewId);

	void RenameNode(UDisplayClusterBlueprint* Blueprint, const FString& OldId, const FString& NewId);
	void RemoveNode(UDisplayClusterBlueprint* Blueprint, const FString& Id);
	void RenameViewport(UDisplayClusterBlueprint* Blueprint, const FString& OldId, const FString& NewId);
	void RemoveViewport(UDisplayClusterBlueprint* Blueprint, const FString& Id);

	/** The viewport with this id in any node of the cluster, or null. OutNodeId receives its node's id. */
	UDisplayClusterConfigurationViewport* FindViewportInCluster(const UDisplayClusterConfigurationCluster* Cluster, const FString& ViewportId, FString* OutNodeId = nullptr);
}
