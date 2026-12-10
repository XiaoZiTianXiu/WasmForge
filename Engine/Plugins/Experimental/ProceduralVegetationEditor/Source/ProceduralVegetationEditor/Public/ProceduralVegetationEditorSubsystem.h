// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "ProceduralVegetationEditorTypes.h"

#include "ProceduralVegetationEditorSubsystem.generated.h"

class FPackageReloadedEvent;
class IPCGBaseSubsystem;
class IPCGGraphExecutionSource;
class UPCGDefaultExecutionSource;
class UPCGGraphInterface;
class UPCGNode;
class UPVExportEntry;
class UProceduralVegetationGraph;
enum class EPCGChangeType : uint32;
enum class EPCGGenerationStatus : uint8;
enum class EPackageReloadPhase : uint8;

/** The latest execution of one graph, kept by UProceduralVegetationEditorSubsystem together with its node outputs. */
USTRUCT()
struct FPVEGraphExecution
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UPCGDefaultExecutionSource> ExecutionSource = nullptr;

	/** Set while the execution is in progress; completed and cleared when PCG reports it done. */
	UPROPERTY()
	TObjectPtr<UPVEExecutionAsyncResult> PendingResult = nullptr;

	/** Set when the graph changes after the execution started. */
	bool bIsOutOfDate = false;
};

/** The latest export of one graph, kept by UProceduralVegetationEditorSubsystem. */
USTRUCT()
struct FPVEGraphExport
{
	GENERATED_BODY()

	/** Set while the export waits or runs; completed and cleared when it ends. */
	UPROPERTY()
	TObjectPtr<UPVEExportAsyncResult> PendingResult = nullptr;

	/** The requested Export nodes, in graph order. */
	TArray<FString> NodeNames;

	/** Used instead of the node's settings when bHasSettingsOverride is set. */
	UPROPERTY()
	FPVExportParams SettingsOverride;

	bool bHasSettingsOverride = false;
	bool bSave = false;
	bool bOverwriteExisting = false;
	bool bIsWaitingForExecution = false;

	/** Set by a stop that arrives while a node is exporting; acted on once that node returns. */
	bool bStopRequested = false;
	FString StopCause;

	/** Set when the asset is deleted or reloaded: the entry is removed once the export has stopped. */
	bool bForgetWhenFinished = false;

	/**
	 * One per requested node while exporting. Each references the node's mesh data in the kept execution and holds a
	 * copy of its settings, so edits made during the export don't change it. Emptied when the export ends.
	 */
	UPROPERTY()
	TArray<TObjectPtr<UPVExportEntry>> Entries;

	/** Package names written so far, saved at the end when bSave is set. */
	TArray<FString> CreatedPackageNames;

	/** Nanite foliage part meshes the export created or rebuilt for the meshes it wrote; saved at the end where allowed when bSave is set. */
	TArray<FString> PartPackageNames;

	/** Filled as nodes finish, and kept after the export ends for GetExportState. */
	FPVEExportResult Result;
	bool bHasResult = false;
};

/**
 * Scripting and AI entry point for the Procedural Vegetation Editor (PVE).
 *
 * Python: unreal.get_editor_subsystem(unreal.ProceduralVegetationEditorSubsystem).
 * The same functions are AI tools over MCP. A PVE graph is a PCG graph, so PCG's graph
 * tools (connect pins, update node settings, read graph structure) also work on the
 * graphs these functions return.
 */
UCLASS(BlueprintType, MinimalAPI)
class UProceduralVegetationEditorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}

	virtual UObject* ResolveToolDispatchTarget() const override;
	
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * Creates a new PVE asset and returns the graph inside it. Pass that graph to AddNode and to
	 * PCG's graph tools. The asset is left unsaved.
	 *
	 * Without a Source the graph is empty. With one, the new asset is a copy of it, made the same
	 * way as the editor's Create dialog. The samples that ship with PVE are listed by
	 * ListAssets(FolderPath = "/ProceduralVegetationEditor"). A copy keeps the source's Export node
	 * settings, so set your own export destination before exporting a copied sample.
	 *
	 * @param Name          Asset name, e.g. "PVE_Birch". If it's taken, a unique name is used instead.
	 * @param Path          Content folder for the asset.
	 * @param Source        Optional PVE asset, or the graph inside one, to copy. Anything else raises an
	 *                      error, including the instance inside a Subgraph node, and nothing is created.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API UProceduralVegetationGraph* CreateGraph(const FString& Name, const FString& Path = TEXT("/Game/PVE"), UObject* Source = nullptr);
	
	/**
	 * Returns the graph inside a PVE asset. Pass it to AddNode and to PCG's graph tools.
	 * Raises an error if the object isn't a PVE asset or has no graph. The instance inside a
	 * Subgraph node is refused too: its graph belongs to the PVE asset it points at, so call
	 * GetGraph on that asset instead.
	 *
	 * @param Asset A PVE asset (ProceduralVegetation).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API UProceduralVegetationGraph* GetGraph(UObject* Asset) const;

	/**
	 * Returns the type names of all PVE nodes that can be added, sorted. These are the exact,
	 * case-sensitive names AddNode, DescribeNode and GetNodeSchema expect, e.g.
	 * "ProceduralVegetationGrower" or "ProceduralVegetationMesher". They differ from the
	 * titles the editor shows ("Grower", "Mesh Builder"). Deprecated nodes are excluded.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API TArray<FString> ListNodeTypes() const;

	/** Returns the editor title and tooltip of a PVE node type. Raises an error for an unknown type name. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API FPVENodeDescription DescribeNode(const FString& NodeTypeName) const;

	/**
	 * Lists PVE data assets: grower presets, growth data and plant profiles. There can be
	 * hundreds of presets, so filter where possible. All filters are optional.
	 *
	 * @param ClassName		Only this asset class: "ProceduralVegetationGrowerPreset",
	 *						"ProceduralVegetationGrowthDataAsset" or "ProceduralVegetationPlantProfileDataAsset".
	 * @param FolderPath	Only assets under this content folder, e.g. "/ProceduralVegetationEditor/Presets".
	 *						Raises an error if the folder doesn't exist.
	 * @param NameContains	Only assets whose name contains this text (case-insensitive), e.g. "Beech".
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API TArray<FPVEDataAssetSummary> ListDataAssets(
		const FString& ClassName = TEXT(""),
		const FString& FolderPath = TEXT(""),
		const FString& NameContains = TEXT("")) const;
	
	/**
	 * Returns the object paths of PVE assets (plants), sorted. Pass a path to load_asset, or use it
	 * as the Source of CreateGraph over MCP. The samples that ship with PVE are under
	 * "/ProceduralVegetationEditor". All filters are optional.
	 *
	 * @param FolderPath    Only assets under this content folder, e.g. "/ProceduralVegetationEditor".
	 *                                              Raises an error if the folder doesn't exist.
	 * @param NameContains  Only assets whose name contains this text (case-insensitive), e.g. "Shrub".
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API TArray<FString> ListAssets(
			const FString& FolderPath = TEXT(""),
			const FString& NameContains = TEXT("")) const;

	/**
	 * Adds a PVE node to a PVE graph as one undoable step, and returns the node with the name it got.
	 * PCG's own add-node tool rejects PVE node types; use this instead.
	 *
	 * @param GraphOrAsset	A PVE graph, or the PVE asset that contains it. Other PCG graphs are refused.
	 * @param NodeTypeName	Exact type name from ListNodeTypes, e.g. "ProceduralVegetationGrower".
	 * @param NodeName		Optional unique name for the node. Leave empty to have one generated.
	 *						Raises an error if the name is already used in the graph.
	 * @param NodeTitle		Optional title shown on the node. Empty keeps the default title.
	 * @param NodeComment	Optional comment bubble text.
	 * @param PositionX		Graph X position. Nodes are about 200 units wide.
	 * @param PositionY		Graph Y position. Nodes are about 100 units tall.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API FPVEAddNodeResult AddNode(
		UObject* GraphOrAsset,
		const FString& NodeTypeName,
		const FString& NodeName = TEXT(""),
		const FString& NodeTitle = TEXT(""),
		const FString& NodeComment = TEXT(""),
		int32 PositionX = 0,
		int32 PositionY = 0);

	/**
	 * Returns the input and output pins of a PVE node type. The main data pins are "In" and
	 * "Out"; other pins take settings nodes or side inputs and have typed labels such as
	 * "Foliage" or "Profile". Pins created at runtime (e.g. per Foliage Palette entry) aren't
	 * listed; use SuggestPinConnections on the live nodes for those. Raises an error for an
	 * unknown type name.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API FPVENodeSchema GetNodeSchema(const FString& NodeTypeName) const;

	/**
	 * Returns every output-to-input pin pairing between two existing nodes that PCG's type
	 * check accepts. An empty result means the nodes can't be connected directly. Pairings
	 * with bDirectMatch false connect through a conversion or filter node.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API TArray<FPVEPinConnectionHint> SuggestPinConnections(const UPCGNode* FromNode, const UPCGNode* ToNode) const;

	/**
	 * Executes (runs) a PVE graph without the PVE editor and returns a result to await. Results change
	 * only when you call this: editing the graph marks its latest execution out of date (see
	 * GetExecutionState) instead of executing it again. Only the latest execution of each graph is kept.
	 * Its node outputs stay in memory until the graph is executed again, the asset is reloaded, a delete
	 * of the asset starts (even if it's then cancelled), or the editor closes. Starting a delete also
	 * cancels an execution that's in progress. Each execution also leaves a few KB of PCG editor records
	 * that stay until the editor closes.
	 *
	 * Messages come from the nodes that run in this execution. PCG reuses cached results only for nodes
	 * that reported nothing on the graph, so a problem a node writes only to the log may not be reported
	 * again when the graph is executed again.
	 *
	 * The result completes with an error if GraphOrAsset isn't a PVE asset or PVE graph or is an embedded
	 * subgraph, if the graph is already executing (wait for it, or call CancelExecution), if the execution
	 * is cancelled (also when the caller cancels the result, e.g. from an MCP client), or if it stops
	 * before finishing.
	 *
	 * @param GraphOrAsset	A PVE asset or the graph inside one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Execute", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API UPVEExecutionAsyncResult* ExecuteGraph(UObject* GraphOrAsset);

	/**
	 * Cancels the graph's execution if one is in progress; its result completes with a "cancelled" error.
	 * Returns true if an execution was cancelled, false if none was in progress. Raises an error if
	 * GraphOrAsset isn't a PVE asset or PVE graph, or is an embedded subgraph.
	 *
	 * @param GraphOrAsset	A PVE asset or the graph inside one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Execute", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API bool CancelExecution(UObject* GraphOrAsset);

	/**
	 * Returns whether the graph is executing, whether a finished execution is kept, and whether the graph
	 * changed after that execution started. Use it to check on an execution after a timed-out call.
	 * Raises an error if GraphOrAsset isn't a PVE asset or PVE graph, or is an embedded subgraph.
	 *
	 * @param GraphOrAsset	A PVE asset or the graph inside one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API FPVEExecutionState GetExecutionState(UObject* GraphOrAsset) const;

	/**
	 * Returns the Export nodes of a PVE graph with their settings, in graph order: all of them, or the one named.
	 * The graph is only read. Raises an error if GraphOrAsset isn't a PVE asset or PVE graph or is an embedded
	 * subgraph, or if ExportNode doesn't name an Export node of the graph (the message lists its Export nodes).
	 *
	 * @param GraphOrAsset	A PVE asset or the graph inside one.
	 * @param ExportNode	Optional name of one Export node, as returned by AddNode. Empty returns every Export node.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API TArray<FPVEExportNodeSettings> GetExportSettings(UObject* GraphOrAsset, const FString& ExportNode = TEXT("")) const;

	/**
	 * Returns whether exports in this project use Nanite, keep Nanite foliage and can use Nanite voxels, the way the
	 * editor's Export decides it. Nanite is used whenever the project's default RHI supports it. An export that asks for
	 * Nanite foliage keeps it as Nanite Assembly parts when Nanite Foliage or Nanite Assemblies is enabled, even without
	 * Nanite support; otherwise the foliage is merged into the mesh. Without voxels, Voxelize shape preservation is
	 * dropped. All depend on project settings the editor reads at startup, so restart the editor after changing them.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API FPVEExportSupport GetExportSupport() const;

	/**
	 * Exports the meshes of a PVE graph's Export nodes as Static Mesh or Skeletal Mesh assets, without dialogs, and
	 * returns a result to await. Exports every Export node, or the one named, with each node's own settings (see
	 * GetExportSettings), from the graph's latest execution: call ExecuteGraph first. If the graph is still executing,
	 * the export waits for it. One node is exported per editor frame, with a progress window that can cancel it. The
	 * editor is busy while a node is exported, which can take minutes for large plants with Nanite.
	 *
	 * Nothing is written when a check fails: a destination is in engine content or an engine plugin (copies of the
	 * samples point into PVE's own content; set another destination with ExportWithSettings), a destination isn't
	 * valid, two nodes would write the same asset, or an asset exists where the node's Asset Replace Policy is Replace
	 * and bOverwriteExisting is false. If a node fails, the export stops there, like the editor's Export, and the assets
	 * of earlier nodes are kept, and saved with bSave. Where the project can't use what the settings ask for (see
	 * GetExportSupport), the asset is written the way the editor's Export writes it and the node's Warnings say so. Like
	 * the editor's Export, Nanite foliage part meshes are created or rebuilt next to the foliage meshes they come from,
	 * and the node's Warnings name them. With bSave, those in folders an export may write to are saved too; the others
	 * (e.g. inside PVE's own content, for copies of the samples) are named in the result's Warnings. Save those too, or
	 * the saved mesh's Nanite foliage breaks once the editor restarts.
	 *
	 * The result completes with an error if GraphOrAsset isn't a PVE asset or PVE graph, the graph has no execution or
	 * changed since its execution, it's already exporting (wait for it, or call CancelExport), a check fails, the export
	 * is cancelled (by the caller, CancelExport or the progress window; GetExportState then has each node's status), the
	 * execution it waited for doesn't finish, or the asset is deleted or reloaded. Otherwise its value lists each node's
	 * status, created asset paths and warnings.
	 *
	 * @param GraphOrAsset			A PVE asset or the graph inside one.
	 * @param ExportNode			Optional name of one Export node, as returned by GetExportSettings. Empty exports every Export node.
	 * @param bSave					Save the created assets. With source control, they're checked out or marked for add.
	 * @param bOverwriteExisting	Allow replacing existing assets where the node's Asset Replace Policy is Replace.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API UPVEExportAsyncResult* Export(UObject* GraphOrAsset, const FString& ExportNode = TEXT(""), bool bSave = false, bool bOverwriteExisting = false);

	/**
	 * Like Export, but exports one Export node with Settings instead of its own settings. The node isn't changed. Start
	 * from the node's settings (GetExportSettings) and change what you need: Settings must be complete, since a field
	 * left out over MCP gets its default value, not the node's. In Python, change fields with set_editor_property.
	 *
	 * @param GraphOrAsset			A PVE asset or the graph inside one.
	 * @param ExportNode			The Export node to export. May be empty when the graph has exactly one.
	 * @param Settings				The export settings for this export.
	 * @param bSave					Save the created assets. With source control, they're checked out or marked for add.
	 * @param bOverwriteExisting	Allow replacing existing assets when Settings' Asset Replace Policy is Replace.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API UPVEExportAsyncResult* ExportWithSettings(UObject* GraphOrAsset, const FString& ExportNode, const FPVExportParams& Settings, bool bSave = false, bool bOverwriteExisting = false);

	/**
	 * Returns whether the graph's export is waiting or running, how far it is, and the latest finished export's result.
	 * Use it to check on an export after a timed-out call. Raises an error if GraphOrAsset isn't a PVE asset or PVE
	 * graph, or is an embedded subgraph.
	 *
	 * @param GraphOrAsset	A PVE asset or the graph inside one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API FPVEExportState GetExportState(UObject* GraphOrAsset) const;

	/**
	 * Cancels the graph's export if one is waiting or running, and returns true if there was one. A node being exported
	 * stops at its next progress step and its partly written assets are removed; if it finishes first, its assets are
	 * kept. Assets of finished nodes are kept, and saved if the export was started with bSave. The result completes
	 * once the export has stopped, with a "cancelled" error, and GetExportState has each node's status. Raises an error
	 * if GraphOrAsset isn't a PVE asset or PVE graph, or is an embedded subgraph.
	 *
	 * @param GraphOrAsset	A PVE asset or the graph inside one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Execute", PythonCallable), Category = "PVE")
	PROCEDURALVEGETATIONEDITOR_API bool CancelExport(UObject* GraphOrAsset);

private:
	void OnPCGSourceGenerationDone(IPCGBaseSubsystem* PCGSubsystem, IPCGGraphExecutionSource* ExecutionSource, EPCGGenerationStatus Status);
	void OnExecutedGraphChanged(UPCGGraphInterface* Graph, EPCGChangeType ChangeType);
	void OnAssetsPreDelete(const TArray<UObject*>& Assets);
	void OnPackageReloaded(EPackageReloadPhase Phase, FPackageReloadedEvent* Event);

	/** Releases executions whose caller cancelled the result. Returns false once none are in progress, which stops the ticker. */
	bool ReleaseCancelledExecutions();

	/**
	 * Forgets the graph's kept execution and stops listening to the graph, then cancels the execution if it's in progress
	 * and cleans up its execution source.
	 */
	void ReleaseExecution(UProceduralVegetationGraph* Graph);

	/** The latest execution of each graph executed through ExecuteGraph. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExecution> GraphExecutions;

	/** Polls pending results for cancellation while any execution is in progress. */
	FTSTicker::FDelegateHandle CancellationTicker;

	UPVEExportAsyncResult* StartExport(const TCHAR* FunctionName, UObject* GraphOrAsset, const FString& ExportNode, const FPVExportParams* SettingsOverride, bool bSave, bool bOverwriteExisting);

	/** Snapshots the requested nodes from the kept execution and checks them again. Returns false with OutError when nothing may be written. */
	bool BeginExportingNodes(UProceduralVegetationGraph* Graph, FString& OutError);

	/** Starts or fails a graph's waiting export once its execution has completed. */
	void ResumeWaitingExport(UProceduralVegetationGraph* Graph);

	/** Exports the next node of each exporting graph. Returns false once no export is waiting or running, which stops the ticker. */
	bool TickExports();

	void ExportNextNode(UProceduralVegetationGraph* Graph);

	/**
	 * Ends a graph's export: waits for mesh builds, saves if asked, keeps the result for GetExportState and completes
	 * the pending result. StopCause says why it stopped early (e.g. "was cancelled"); empty completes it with a value.
	 * bCanSave is false while the editor closes.
	 */
	void FinishExport(UProceduralVegetationGraph* Graph, const FString& StopCause = FString(), bool bCanSave = true);

	/** Stops a graph's export at once, or once the node being exported returns. bForget also drops its kept result. */
	void StopExport(UProceduralVegetationGraph* Graph, const FString& StopCause, bool bForget);

	/** The latest export of each graph exported through Export or ExportWithSettings. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UProceduralVegetationGraph>, FPVEGraphExport> GraphExports;

	/** Runs while any export is waiting or running. */
	FTSTicker::FDelegateHandle ExportTicker;

	/** True while a node is inside PVE's export, which can run other code: its progress window ticks Slate. */
	bool bIsExportingNode = false;
};
