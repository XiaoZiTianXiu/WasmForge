// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterConfiguratorScriptTypes.h"
#include "EditorSubsystem.h"
#include "Templates/SubclassOf.h"
#include "UObject/WeakObjectPtr.h"

#include "DisplayClusterConfiguratorEditorSubsystem.generated.h"

#define UE_API DISPLAYCLUSTERCONFIGURATOR_API

class ADisplayClusterRootActor;
class UMediaOutput;
class UMediaSource;
class UDisplayClusterBlueprint;
class UDisplayClusterConfigurationClusterNode;
class UDisplayClusterConfigurationData;
class UDisplayClusterConfigurationHostDisplayData;
class UDisplayClusterConfigurationViewport;

/**
 * Script API for authoring nDisplay config assets (nDisplay Blueprints) and keeping placed stages in sync with them.
 *
 * Identifiers: a cluster node is its node id (the key in Cluster.Nodes); a viewport is its viewport id, which is unique
 * across the whole cluster; a host is the host address string used by ClusterNode.Host.
 *
 * Failures raise (RuntimeError in Python), including a null asset or stage argument.
 *
 * Every function that changes an asset records one undo transaction, marks the asset dirty, and applies the same change
 * to every stage (DisplayClusterRootActor) of that asset placed in a loaded editor world, inside the same transaction, so
 * Multi-User replicates it to render nodes. To change other config properties from Python, edit the asset's config
 * (unreal.get_default_object(bp.generated_class()).current_config_data) with edit_property() or inside
 * unreal.ScopedEditorTransaction; set_editor_property() alone is not undoable and does not reach render nodes.
 */
UCLASS(MinimalAPI)
class UDisplayClusterConfiguratorEditorSubsystem
	: public UEditorSubsystem
{
	GENERATED_BODY()

public:
	UE_API UDisplayClusterBlueprint* ImportAsset(UObject* InParent, const FName& InName, const FString& InFilename);

	UE_API bool ReimportAsset(UDisplayClusterBlueprint* InBlueprint);

	UE_API UDisplayClusterConfigurationData* ReloadConfig(UDisplayClusterBlueprint* InBlueprint, const FString& InConfigPath);

	UE_API bool RenameAssets(const TWeakObjectPtr<UObject>& InAsset, const FString& InNewPackagePath, const FString& InNewName);

	UE_API bool SaveConfig(UDisplayClusterConfigurationData* InConfiguratorEditorData, const FString& InConfigPath);

	// Convert configuration to string
	UE_API bool ConfigAsString(UDisplayClusterConfigurationData* InConfiguratorEditorData, FString& OutString) const;

public:
	// Topology (DisplayClusterConfiguratorEditorSubsystem_Topology.cpp)

	/** Adds a cluster node with a 1920x1080 window at (0,0). The first node of a cluster becomes the primary node.
	 *  Raises if Blueprint is null, NodeId is empty, contains characters invalid in a node id, or is already used. */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationClusterNode* AddClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& Host = TEXT("127.0.0.1"));

	/** Removes a cluster node and its viewports, and removes the node and its viewports from every reference list
	 *  (primary node, failover lists, media node lists, per-node color grading and OCIO, ICVFX camera hidden viewports in
	 *  the asset's camera components). If it was the primary node, the first remaining node becomes primary.
	 *  Raises if the node doesn't exist. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RemoveClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId);

	/** Renames a node and updates every reference to it. Returns the node (a new object: previous handles are stale).
	 *  Raises if NodeId doesn't exist or NewNodeId is empty, invalid or used. */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationClusterNode* RenameClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& NewNodeId);

	/** Copies a node and its viewports. Copied viewports get unique ids made from the originals (VP_0 -> VP_1 ...);
	 *  read them with node.get_viewport_ids(). The copy is not primary and is not added to any reference list.
	 *  Raises like RenameClusterNode. */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationClusterNode* DuplicateClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& NewNodeId);

	/** Raises if the node doesn't exist. Read with config.get_primary_node(). */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetPrimaryNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId);

	/** Adds a viewport covering the node's whole window. Raises if the node doesn't exist, or ViewportId is empty,
	 *  invalid, or used by any viewport in the cluster.
	 *  The viewport gets the default projection policy with no parameters (no screen or mesh), so it doesn't render
	 *  until its projection policy is set up in a separate step, whose type and parameters depend on the policy: set
	 *  them on a copy of viewport.projection_policy with set_editor_property, then set the copy back on the viewport. */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationViewport* AddViewport(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& ViewportId);

	/** Raises if the viewport doesn't exist. Also removes it from per-viewport color grading, OCIO and ICVFX hidden-viewport lists. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RemoveViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId);

	/** Returns the viewport (a new object). Updates references. Raises if missing / NewViewportId empty, invalid or used. */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationViewport* RenameViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId, const FString& NewViewportId);

	/** Moves a viewport, with its id and settings, to another node. Returns the viewport (a new object). */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationViewport* MoveViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId, const FString& NewNodeId);

	/** Finds a viewport by id alone. Raises if no node has it. Its node is viewport.get_outer(). */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationViewport* GetViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId);

	/** Distinct host addresses of the cluster's nodes, in node order. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FString> GetHosts(UDisplayClusterBlueprint* Blueprint);

	/** The Output Mapping layout of a host (name, color, position, size, visibility, lock), created (transacted) if the
	 *  Output Mapping view never created it. Edit its properties with edit_property. Raises if no node uses Host. */
	UFUNCTION(meta = (PythonCallable))
	UE_API UDisplayClusterConfigurationHostDisplayData* GetHostDisplayData(UDisplayClusterBlueprint* Blueprint, const FString& Host);

	/** Changes the host of every node on Host to NewHost and keeps the host's layout. Raises if Host is unused or NewHost is empty or used. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RenameHost(UDisplayClusterBlueprint* Blueprint, const FString& Host, const FString& NewHost);

	/** Moves one node to another host (created if new), keeping the layout of both hosts. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetClusterNodeHost(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& Host);

	/** Removes a host and every node on it (the Output Mapping "Delete host" action). Raises if no node uses Host. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void RemoveHost(UDisplayClusterBlueprint* Blueprint, const FString& Host);

public:
	// Asset I/O, validation, MPCDI (DisplayClusterConfiguratorEditorSubsystem_Assets.cpp)

	/** Writes the asset as an .ndisplay file (JSON 5.00) and records FilePath as the asset's export path
	 *  (config.path_to_config). The format carries topology, scene components, sync, network, failover, projection
	 *  policies and postprocess. It does NOT carry ICVFX cameras, stage settings, OCIO, color grading, media, light cards
	 *  or Output Mapping layout: the asset is the source of truth, and .ndisplay files are for launching nodes.
	 *  Raises if the cluster has no primary node, FilePath is empty or not writable, or serialization fails.
	 *  Not transacted (the asset's data doesn't change; the export path is a per-user setting). */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ExportConfig(UDisplayClusterBlueprint* Blueprint, const FString& FilePath);

	/** The same JSON as ExportConfig, as a string, without writing a file or changing the export path. */
	UFUNCTION(meta = (PythonCallable))
	UE_API FString ExportConfigToString(UDisplayClusterBlueprint* Blueprint);

	/** Re-reads the asset's config from an .ndisplay file and recompiles the asset. Empty FilePath uses the file the
	 *  asset was imported from (config.imported_path); a non-empty FilePath becomes the new import path.
	 *  Replaces the whole config: stage settings, ICVFX, OCIO and media settings go back to defaults, because the file
	 *  doesn't carry them. Closes and reopens the asset's editor if it is open. Like any reimport this is not undoable,
	 *  and it reaches Multi-User clients only when the asset is saved.
	 *  Raises if there is no path, the file doesn't exist, or it fails to parse.
	 *  To import a new asset, use unreal.AssetImportTask with the .ndisplay file (no explicit factory). */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ReimportConfig(UDisplayClusterBlueprint* Blueprint, const FString& FilePath = TEXT(""));

	/** Runs the same validators as compiling the asset, plus projection-file, failover and port checks, and returns
	 *  their findings. An empty array means the config is valid. Doesn't compile or change the asset. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FDisplayClusterConfigValidationMessage> ValidateConfig(UDisplayClusterBlueprint* Blueprint);

	/** Creates screens, nodes and viewports from the regions of an MPCDI file, as the Config Editor's "Import MPCDI"
	 *  does. Existing items with the generated names (<Region>_Node, <Region>_Viewport, <Region>_Screen) are updated.
	 *  Returns the node ids created or updated. Transacted, including the placed stages. Like the Config Editor's import,
	 *  it marks the asset structurally modified instead of compiling it, so placed stages keep their undo history.
	 *  Raises if the file doesn't exist or can't be read, the asset's folder isn't writable, or Options names a component
	 *  that doesn't exist. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FString> ImportMPCDI(UDisplayClusterBlueprint* Blueprint, const FString& FilePath, const FDisplayClusterMPCDIImportOptions& Options);

	/** The buffers and regions of an MPCDI (.mpcdi) file. Raises if the file doesn't exist or can't be parsed. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FDisplayClusterMPCDIRegion> GetMPCDIRegions(const FString& FilePath);

public:
	// Stage sync (DisplayClusterConfiguratorEditorSubsystem_Stage.cpp)

	/** Property paths (relative to the config, e.g. "StageSettings.EntireClusterColorGrading" or
	 *  "Cluster.Nodes.Node_0.Viewports.VP_0.ProjectionPolicy") where the stage's config differs from its asset.
	 *  Values edited on the stage stop following later asset edits; this lists them. Empty means the stage matches its asset. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FString> GetStageConfigOverrides(ADisplayClusterRootActor* RootActor);

	/** Copies the asset's values for PropertyPaths onto the stage's config, discarding the stage's overrides, in one
	 *  transaction (the details panel's "Reset to Default"). Paths use C++ or snake_case property names, '.' between
	 *  segments, map elements by key and array elements by index.
	 *  Raises if RootActor is null or not an nDisplay Blueprint instance, PropertyPaths is empty, or a path doesn't resolve. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ResetStageConfigToAsset(ADisplayClusterRootActor* RootActor, const TArray<FString>& PropertyPaths);

	/** Names accepted by FDisplayClusterConfigurationUpscalerSettings.MethodName: the built-in anti-aliasing methods and
	 *  every registered upscaler. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FName> GetUpscalerMethods();

	/** Names of the upscaler parameters that Viewport overrides. Its other parameters follow the stage's Default Upscaler
	 *  Settings (StageSettings.OuterViewportUpscalerSettings). An upscaler's parameters and values are in the property bag
	 *  of its settings: settings.get_editor_property("editing_data"), with get_property_descs() and get_property_value(name).
	 *  Raises if Viewport is null. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FName> GetUpscalerParameterOverrides(UDisplayClusterConfigurationViewport* Viewport);

	/** Makes Viewport override the stage's value of the upscaler parameter ParameterName (bOverride true, keeping the
	 *  viewport's current value), or follow the stage again (false, taking the stage's current value), like the checkbox
	 *  next to the parameter in the details panel. Then set an overridden value with
	 *  set_property_value(name, value) on the bag of the viewport's upscaler settings, inside unreal.ScopedEditorTransaction.
	 *  Only outer viewports have overrides; an ICVFX camera has its own upscaler settings. Transacted; on an asset's
	 *  config, placed stages follow unless they override the value. Does nothing if the override is already set that way.
	 *  Raises if Viewport is null or not part of an nDisplay config, or if its upscaling method has no parameter named
	 *  ParameterName (the message lists the method's parameters). */
	UFUNCTION(meta = (PythonCallable))
	UE_API void SetUpscalerParameterOverride(UDisplayClusterConfigurationViewport* Viewport, FName ParameterName, bool bOverride);

public:
	// Media tiles (DisplayClusterConfiguratorEditorSubsystem_Media.cpp)

	/** Lays out tiled media for a node's backbuffer or an ICVFX camera's inner frustum, like the "Configure Tiles" dialog:
	 *  enables the target's media (and the camera's tiled split), sets the split layout, creates one output (and, for ICVFX,
	 *  one input per receiving node) media object per tile of the given classes, assigns the tile groups to the nodes, and
	 *  initializes stream addresses/ports with the registered media initializers (skipped when the console variable
	 *  nDisplay.Media.MediaAutoInitialization is 0). Replaces the target's existing tile configuration. Transacted.
	 *  Raises if the target doesn't exist, Layout is outside 1-4 x 1-4 or is 1x1 (use full-frame media), a node id is
	 *  unknown, a class is null or abstract, a NodeBackbuffer setup has an input class, receivers or another sender, an
	 *  ICVFX setup has no sending node, or the nodes leave a tile without a sender or a host without a receiver. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ConfigureMediaTiles(UDisplayClusterBlueprint* Blueprint, const FDisplayClusterMediaTileSetup& Setup);

	/** Initializes the stream addresses/ports (or shared memory names) of every media object in the asset, as the media
	 *  details panel does when a media object is assigned, including the seamless bloom maps' media (Stage Settings >
	 *  Bloom Settings, and each ICVFX camera's Bloom Map). Transacted. Returns the number of media objects initialized:
	 *  objects no registered initializer supports are skipped, and nothing is initialized (0) when the console variable
	 *  nDisplay.Media.MediaAutoInitialization is 0. */
	UFUNCTION(meta = (PythonCallable))
	UE_API int32 InitializeMediaObjects(UDisplayClusterBlueprint* Blueprint);

	/** Sets up the media of the seamless bloom map (Stage Settings > Bloom Settings), like the Bloom Media Configuration
	 *  dialog: map nodes render the map and send it through a new media output of MediaOutputClass, and render nodes
	 *  receive it through a new media source of MediaSourceClass, both set up for the bloom map. Replaces Map Node Media
	 *  Outputs and Render Node Media Inputs; doesn't turn seamless bloom on. With both node lists empty, uses the dialog's
	 *  starting choice: the nodes of the current setup, or headless nodes and nodes without viewports as map nodes and the
	 *  others as render nodes. Transacted, and applied to placed stages.
	 *  Raises if Blueprint is null, a node id is unknown, a class is missing or abstract, or the setup is one the dialog
	 *  refuses: the media can't work together or reach several render nodes, a list is empty, a node is in both lists,
	 *  network media has more than one map node, or local media leaves a host with render nodes without exactly one map node. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ConfigureBloomMedia(UDisplayClusterBlueprint* Blueprint, TSubclassOf<UMediaOutput> MediaOutputClass, TSubclassOf<UMediaSource> MediaSourceClass,
		const TArray<FString>& MapNodeIds, const TArray<FString>& RenderNodeIds);
};

#undef UE_API
