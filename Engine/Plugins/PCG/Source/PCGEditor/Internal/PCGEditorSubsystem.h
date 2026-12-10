// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "PCGAssetExporter.h"
#include "PCGEditorScriptingTypes.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "PCGEditorSubsystem.generated.h"

class UAsyncFunctionResultVoid;
class UPCGDataAsset;
struct FPCGDataCollection;

namespace UE::PCGEditorScripting
{
	class FPCGAttributePropertySelectorConverter;
}

/**
 *  Editor scripting operations for building, inspecting and executing PCG graphs
 */
UCLASS()
class UPCGEditorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	// ~USubsystem implementation
	PCGEDITOR_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	PCGEDITOR_API virtual void Deinitialize() override;
	// ~End USubsystem implementation

	// ~IToolsetProvider implementation
	virtual bool UsesInstanceDispatch() const override { return true; }
	PCGEDITOR_API virtual UObject* ResolveToolDispatchTarget() const override;
	// ~End IToolsetProvider implementation

	/** Finds graph assets for native callers, with an optional path filter. */
	PCGEDITOR_API TArray<FString> FindGraphPaths(const TSet<FName>& PackagePaths, TFunctionRef<bool(const FString&)> PathPredicate);

	// Graph -----------------------------------------------------------------------------------------------------------
	/**
	 * Creates a new unsaved PCG graph asset with a unique name.
	 *
	 * @param Name - Name for the new PCG graph asset (e.g., "PCG_ForestScatter")
	 * @param Path - Content folder path where the asset should be created. Defaults to "/Game/PCG"
	 * @return The created PCG graph
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Graph")
	PCGEDITOR_API UPCGGraph* CreateGraph(const FString& Name, const FString& Path = TEXT("/Game/PCG"));

	/** Collapses at least two nodes into a subgraph.
	 * Empty AssetPath creates an embedded graph; otherwise creates a new unsaved asset named Name in the folder specified by AssetPath.
	 * Nodes must belong directly to Graph; input/output nodes are rejected.
	 * Comment boxes containing selected node positions and no unselected node positions move to the subgraph too.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Subgraphs")
	PCGEDITOR_API UPCGGraph* CollapseNodesToSubgraph(UPCGGraph* Graph, const TArray<UPCGNode*>& Nodes, const FString& Name, const FString& AssetPath = FString());

	/** Lists the embedded graphs owned by Graph, including unused ones. An embedded Graph lists its owner's graphs. */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Subgraphs")
	PCGEDITOR_API TArray<UPCGGraph*> ListEmbeddedSubgraphs(UPCGGraph* Graph);

	/** Changes an embedded graph's display name. Name must be nonempty and unique among its siblings, ignoring case. */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Subgraphs")
	PCGEDITOR_API bool RenameEmbeddedSubgraph(UPCGGraph* EmbeddedGraph, const FString& Name);

	/** Deletes an embedded graph. Referenced graphs raise a script error unless bAllowReferenced is true, which clears references and leaves missing-subgraph nodes. */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Subgraphs")
	PCGEDITOR_API bool DeleteEmbeddedSubgraph(UPCGGraph* EmbeddedGraph, bool bAllowReferenced = false);

	/**
	 * Controls automatic graph regeneration without requiring an open graph editor. Shares the toolbar's transient pause state.
	 * Ordinary change notifications are deferred until resume; forced notifications and explicit execution can bypass the pause.
	 * Restore the previous state after edits, including on failure. Closing the graph editor also resumes regeneration.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, NonTransactableToolCall, AIAccessMode = "Write"), Category = "PCG|Graph")
	PCGEDITOR_API void SetGraphAutomaticRegenerationPaused(UPCGGraph* Graph, bool bPaused);

	/** Returns whether automatic regeneration is paused for the graph by the user or scripting. Excludes temporary notification suppression. */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Graph")
	PCGEDITOR_API bool IsGraphAutomaticRegenerationPaused(const UPCGGraph* Graph);

	// Graph Params -----------------------------------------------------------------------------------------------------
	/**
	 * Returns the graph's name, description, nodes, and connections.
	 *
	 * @param Graph - Graph to inspect
	 * @return FPCGGraphStructure with graph name, description, nodes, and edges
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|GraphParams")
	PCGEDITOR_API FPCGGraphStructure GetGraphStructure(const UPCGGraph* Graph);

	/**
	 * Adds one or more graph user parameters to a specific PCG graph, such that they will be overridable in per graph instance.
	 *
	 * @param Graph - Graph to add graph parameter to
	 * @param Params - TArray<FPCGParamDefinition> An array of UStruct for Name, Type, Description, ContainerType (optional) and DefaultValueJson (optional). If user explicitly want special default values the DefaultValueJson MUST be set, otherwise OMIT DefaultValueJson for standard UE default values!
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|GraphParams")
	PCGEDITOR_API void SetGraphParams(UPCGGraph* Graph, const TArray<FPCGParamDefinition>& Params);

	/**
	 * Removes graph parameters to a specific PCG graph, such that they are not overridable anymore.
	 *
	 * @param Graph - Graph to remove graph parameter(s) from
	 * @param ParamNames - An array of existing param names that will be removed.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|GraphParams")
	PCGEDITOR_API void RemoveGraphParams(UPCGGraph* Graph, const TArray<FName>& ParamNames);

	/**
	 * Returns the schema for a PCG Graph's graph parameters
	 *
	 * @param Graph - Graph to get the graph parameters of.
	 * @return FPCGGraphSchema with graph name, params schema (JSON), input/output pins
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|GraphParams")
	PCGEDITOR_API FPCGGraphSchema GetGraphSchema(const UPCGGraph* Graph);

	/**
	 * Returns the description of a PCG graph.
	 *
	 * @param Graph - Graph to get the description of.
	 * @return The graph's description text, or empty string if the graph has no description set.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|GraphParams")
	PCGEDITOR_API FString GetGraphDescription(const UPCGGraph* Graph);

	/**
	 * Set the description of a PCGGraph
	 *
	 * @param Graph - Graph to set description of.
	 * @param Description - New description of graph
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|GraphParams")
	PCGEDITOR_API void SetGraphDescription(UPCGGraph* Graph, const FString& Description);

	// Graph Instance --------------------------------------------------------------------------------------------------
	/**
	 * Gets all actors with a PCG graph instance in the scene.
	 *
	 * @return Array of FPCGGraphInstanceInfo for all actors with a graph instance
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|GraphInstance")
	PCGEDITOR_API TArray<FPCGGraphInstanceInfo> ListGraphInstances();

	/**
	* Spawns a PCG Volume with associated Graph Instance into the scene, optionally with Graph Param overrides.
	*
	* @param Graph - The PCG graph to spawn an instance of
	* @param Name - The name of the PCGVolume actor to spawn in the scene.
	* @param Transform - The transform to use for the new PCGVolume actor. Place at the origin unless there is a reason not to and use default scale3D of {"x": 25,"y": 25,"z": 10}
	* @param JsonParams - (Optional) JSON string representing JsonObject for the params to set. MUST be in format: {{"property_1_name": "property_1_value"}, ...}
	*	The default values for the graph params will be used if not set.
	* @return UStruct with information of the created actor and the corresponding graph instance
	*/
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|GraphInstance")
	PCGEDITOR_API FPCGGraphInstanceInfo SpawnGraphInstance(UPCGGraph* Graph, const FString& Name, const FTransform& Transform, const FString& JsonParams = "");

	// Graph Instance Params --------------------------------------------------------------------------------------------
	/**
	 * Schedules generation and returns immediately. Returns an error if the source is already generating. Allow editor ticks for generation to progress.
	 * Completion includes generation post-processing. Error reports invalid input, scheduling failure, cancellation or abandonment.
	 * Value contains captured node messages, which can include errors even when Error is empty.
	 *
	 * @param ExecutionSource - Object implementing PCGGraphExecutionSource, such as a PCG component or a source returned by GetExecutionSources.
	 * @return Async result to retain until bIsComplete is true, when Error and Value are available.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, NonTransactableToolCall, AIAccessMode = "Execute"), Category = "PCG|GraphInstanceParams")
	PCGEDITOR_API UPCGExecuteGraphInstanceAsyncResult* ExecuteGraphInstance(UObject* ExecutionSource);

	/**
	 * Returns an async result for the source's current generation, without starting or restarting it. Returns an error if no generation is active.
	 * Await the result in Python, or allow editor ticks until it completes, then inspect Error and Value as with ExecuteGraphInstance.
	 * @param ExecutionSource - Object implementing PCGGraphExecutionSource, such as a PCG component.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, NonTransactableToolCall, AIAccessMode = "Read"), Category = "PCG|GraphInstanceParams")
	PCGEDITOR_API UPCGExecuteGraphInstanceAsyncResult* WaitForGraphInstance(UObject* ExecutionSource);

	/**
	 * Gets the graph instance params of a specific actor, actor MUST have a graph instance
	 *
	 * @param PCGVolume - The actor to get graph instance params from
	 * @return FInstancedPropertyBag containing the filtered graph instance parameters
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|GraphInstanceParams")
	PCGEDITOR_API FInstancedPropertyBag GetGraphInstanceParams(const APCGVolume* PCGVolume);

	/**
	 * Sets the graph instance params of a specific actor, actor MUST have a graph instance
	 *
	 * @param PCGVolume - The actor to set graph instance params for
	 * @param JsonParams - JSON string representing JsonObject for the params to set. MUST be in format: {{"property_1_name": "property_1_value"}, ...}
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|GraphInstanceParams")
	PCGEDITOR_API void SetGraphInstanceParams(const APCGVolume* PCGVolume, const FString& JsonParams);

	/**
	 * Resets the given graph instance params back to the graph's default values. Actor MUST have a graph instance.
	 *
	 * @param PCGVolume - The actor to reset graph instance params for.
	 * @param ParamNames - Names of the parameters to reset.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|GraphInstanceParams")
	PCGEDITOR_API void ResetGraphInstanceParams(const APCGVolume* PCGVolume, const TArray<FName>& ParamNames);

	// Nodes ----------------------------------------------------------------------------------------------------------
	/**
	 * Returns a list of available native PCG node type names.
	 *
	 * @return Array of native node type names
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	PCGEDITOR_API TArray<FString> ListNativeNodes();

	/**
	 * Lists the PCG graphs that can be used with the Subgraph native node. Only these graphs should be used with
	 * the Subgraph native node.
	 *
	 * @return Array of graph asset paths that can be used with the Subgraph native node
	*/
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	PCGEDITOR_API TArray<FString> ListAvailableSubgraphs(const TArray<FName>& PackagePaths);

	/**
	 * Returns the schema for a PCG node type including input/output pins,
	 * parameters, and their types.
	 *
	 * @param NodeName - Node name
	 * @return FPCGNativeNodeSchema with node name, description, properties schema (JSON), input/output pins
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	PCGEDITOR_API FPCGNativeNodeSchema GetNativeNodeSchema(const FString& NodeName);

	/**
	 * Adds a native node to the graph. 
	 *
	 * @param Graph - Graph to modify.
	 * @param NativeNodeType - The native type of the added node.
	 * @param NodeName - The name of the added node. (Must be unique identifier in the graph)
	 * @param JsonParams - The Json string representing a dictionary of the params to set on the node. Optional. Default is empty. Only non-default params need be included.
	 * @param NodeTitle - The Display Title of the node. Optional. Default is empty.
	 * @param NodeComment - The comment attached to the node, if needed. Default is empty.
	 * @param XPositionIdx - The X coordinate of the position of the node in the editor. Optional. Default is 0. Typical node size X is 200
	 * @param YPositionIdx - The Y coordinate of the position of the node in the editor. Optional. Default is 0. Typical node size Y is 100
	 * @return The Added Node object
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API UPCGNode* AddNode(
		UPCGGraph* Graph,
		const FString& NativeNodeType,
		const FString& NodeName,
		const FString& JsonParams = FString(),
		const FString& NodeTitle = FString(),
		const FString& NodeComment = FString(),
		const int32 XPositionIdx = 0,
		const int32 YPositionIdx = 0);

	/**
	 * Adds a subgraph node to the graph. 
	 *
	 * @param Graph - Graph to modify.
	 * @param SubGraphForNode - The subgraph to use in the added node.
	 * @param NodeName - The name of the added node. (Must be unique identifier in the graph)
	 * @param JsonParams - The Json string representing a dictionary of the params to override on the graph. Optional. Default is empty. Only non-default params need be included
	 * @param NodeTitle - The Display Title of the node. Optional. Default is empty.
	 * @param NodeComment - The comment attached to the node, if needed. Default is empty and will clear the comment.
	 * @param XPositionIdx - The X coordinate of the position of the node in the editor. Optional. Default is 0. Typical node size X is 200
	 * @param YPositionIdx - The Y coordinate of the position of the node in the editor. Optional. Default is 0. Typical node size Y is 100
	 * @return The Added Node object
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API UPCGNode* AddSubgraphNode(
		UPCGGraph* Graph,
		UPCGGraph* SubGraphForNode,
		const FString& NodeName,
		const FString& JsonParams = FString(),
		const FString& NodeTitle = FString(),
		const FString& NodeComment = FString(),
		const int32 XPositionIdx = 0, 
		const int32 YPositionIdx = 0);

	/**
	 * Updates a node by changing its params and/or title.
	 *
	 * @param Node - The node to modify.
	 * @param JsonParams - The Json string representing a dictionary of the params to override. Optional. Default is empty. Only non-default params need be included
	 * @param NodeTitle - The Display Title of the node. Optional. Default is empty. Empty will keep the old title
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API void UpdateNode(UPCGNode* Node, const FString& JsonParams = FString(), const FString& NodeTitle = FString());

	/**
	 * Change the comment on the specified node.
	 *
	 * @param Node - The node to set the comment on. 
	 * @param NodeComment - The comment attached to the node.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API void SetNodeComment(UPCGNode* Node, const FString& NodeComment);
	
	/**
	 * Returns node details including name, position, and all parameter values.
	 *
	 * @param Node - The node to get info from.
	 * @return FPCGNodeInfo with node details including name, position, type, and parameter overrides
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	PCGEDITOR_API FPCGNodeInfo GetNodeInfo(const UPCGNode* Node);

	/**
	 * Change the position of node. 
	 *
	 * @param Node - The node to modify the position. 
	 * @param XPositionIdx - The X coordinate of the position of the node in the editor. 
	 * @param YPositionIdx - The Y coordinate of the position of the node in the editor.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API void RepositionNode(UPCGNode* Node, const int32 XPositionIdx, const int32 YPositionIdx);

	/**
	 * Removes the node from the graph, will also remove edges connected to the node. 
	 *
	 * @param Graph - The graph to remove the node from. 
	 * @param Node - The node to remove. 
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API void RemoveNode(UPCGGraph* Graph, UPCGNode* Node);

	/** Returns whether the pins can connect directly without modifying the graph. Invalid nodes or pin labels raise a script error. */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	PCGEDITOR_API bool ValidateEdge(const UPCGNode* From, const FName& FromPinLabel, const UPCGNode* To, const FName& ToPinLabel) const;

	/** Adds a direct edge and returns true, including for an existing connection. Rejection raises a script error and preserves existing edges. */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API bool TryAddEdge(UPCGNode* From, const FName& FromPinLabel, UPCGNode* To, const FName& ToPinLabel);

	/**
	 * Add an edge between two nodes connected to the specified pins. 
	 *
	 * @param FromNode - The source node of the edge to add. 
	 * @param FromPinLabel - The label of the source pin of the source node. 
	 * @param ToNode - The destination node of the edge to add. 
	 * @param ToPinLabel - The label of the destination pin of the destination node. 
	 * @return The list of nodes (conversions and/or filters) that were added to allow the connection to work. 
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API TArray<UPCGNode*> ConnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel);

	/**
	 * Removes the edge between two nodes connected to the specified pins. 
	 *
	 * @param FromNode - The source node of the edge to add. 
	 * @param FromPinLabel - The label of the source pin of the source node. 
	 * @param ToNode - The destination node of the edge to add. 
	 * @param ToPinLabel - The label of the destination pin of the destination node.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	PCGEDITOR_API void DisconnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel);

	/** Returns registered execution sources as JSON entries with executionSource, gridSize and gridCoordinates.
	 * Pass a PCG component or execution source to restrict the list to its world and graph instance; omit it to list all registered sources.
	 * Does not generate sources or load cells. Pass a returned source to GetNodeDataView.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "PCG|Data")
	PCGEDITOR_API FString GetExecutionSources(UObject* ExecutionSource = nullptr);

	/**
	 * Exports a data collection to a PCG Data Asset using the attribute inspector's save operation. Game thread only.
	 * Headless, commandlet and unattended runs suppress the save dialog; provide Parameters.AssetPath and Parameters.AssetName.
	 * Otherwise, Parameters.bOpenSaveDialog controls whether the destination is chosen interactively.
	 * Parameters.bSaveOnExportEnded controls saving to disk, including unchanged assets.
	 * Returns the asset, or null for empty data, cancellation, export failure or a failed requested save. Save diagnostics are reported separately.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, NonTransactableToolCall, AIAccessMode = "Write"), Category = "PCG|Data")
	PCGEDITOR_API UPCGDataAsset* SaveDataAsAsset(const FPCGDataCollection& Data, const FPCGAssetExporterParameters& Parameters);

	/**
	 * Returns a JSON Data View of a specific node's output data from the supplied execution source.
	 * Enables source and node inspection and requests generation when inspection is first enabled.
	 * Runtime sources refresh through the runtime scheduler. Allow editor ticks and query again while pending;
	 * polling does not repeatedly regenerate. GPU output is read back before serialization.
	 *
	 * @param ExecutionSource - Required object implementing PCGGraphExecutionSource, such as a PCG component or a local cell/runtime source from GetExecutionSources.
	 * @param Node - The node whose output to inspect.
	 * @param PinLabel - Output pin label to read. Defaults to "Out".
	 * @param AttributeName - Filter to a single attribute/property (e.g. "$Position", "$Density", "MyCustomAttr"). Empty = all attributes.
	 * @param StartIndex - Element range start, inclusive, 0-based. Default 0.
	 * @param EndIndex - Element range end, exclusive. -1 means all elements (Python slice convention). Default -1.
	 * @param ExecutionStack - Optional stack path from a selection_required response. Selects a subgraph invocation or loop iteration.
	 * @return JSON text: a data-view object (element_N records) or array of data views when ready; an empty array means a captured empty collection.
	 * Otherwise an object with status, reason and executionSource: pending (capture, execution or readback), selection_required
	 * (executionStacks list), or unavailable (no captured data; does not establish empty output).
	 * Invalid arguments and serialization/readback failures raise script errors. Surface data need not contain point-table elements.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, NonTransactableToolCall, AIAccessMode = "Write"), Category = "PCG|Data")
	PCGEDITOR_API FString GetNodeDataView(
		UObject* ExecutionSource,
		const UPCGNode* Node,
		const FString& PinLabel = TEXT("Out"),
		const FString& AttributeName = FString(),
		const int32 StartIndex = 0,
		const int32 EndIndex = -1,
		const FString& ExecutionStack = FString());

	/* --------------------------------------------------------------------------------------------------------------- */

	/**
	 * Adds a comment box around the given nodes. 
	 *  Note: If the bounding box of the nodes include other nodes, they will be included in the comment.
	 *
	 * @param Graph - Graph to add comment to.
	 * @param Nodes - The list of nodes to include in the comment box.
	 * @param Comment - The comment to put on the comment box.
	 * @param Color - The color of the comment box. Defaults to White
	 * @return The unique id of the comment node. (Can be used to edit/remove the comment)
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|CommentBox")
	PCGEDITOR_API FString AddCommentBox(UPCGGraph* Graph, const TArray<UPCGNode*>& Nodes, const FString& Comment, FLinearColor Color = FLinearColor::White);

	/**
	 * Updates an existing comment box with new nodes and value. 
	 *  Note: If the bounding box of the nodes include other nodes, they will be included in the comment.
	 *
	 * @param Graph - Graph to add comment to.
	 * @param CommentId - The unique id of the comment to update.
	 * @param Nodes - The list of nodes to include in the comment box. If empty, the box will keep its current dimensions.
	 * @param Comment - The new comment to put on the comment box. If empty, will keep the same text as it was. Default is empty.
	 * @param Color - The color of the comment box. Defaults to White
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|CommentBox")
	PCGEDITOR_API void UpdateCommentBox(
		UPCGGraph* Graph,
		const FString& CommentId,
		const TArray<UPCGNode*>& Nodes,
		const FString& Comment = FString(),
		FLinearColor Color = FLinearColor::White);

	/**
	 * Removes a comment box from the graph. Does not affect the nodes it contains.
	 *
	 * @param Graph - Graph to remove the comment from.
	 * @param CommentId - The unique id of the comment to remove.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|CommentBox")
	PCGEDITOR_API void RemoveCommentBox(UPCGGraph* Graph, const FString& CommentId);

	/**
	 * Triggers the user to draw a spline in the viewport to be used later in the world building. Waits for the user to be done. 
	 *
	 * @param ActorLabel - The label of the actor created or if bRedraw, the label of the actor to redraw the spline
	 * @param ActorTag - Tag assigned to the actor
	 * @param bRedraw - false: creates a new actor with the spline. true: find an actor with the label, and replaces its spline.
	 * @param bClosedSpline - true: closed spline (region) false: path.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "PCG|Other")
	PCGEDITOR_API UAsyncFunctionResultVoid* DrawSpline(const FString& ActorLabel, const FString& ActorTag, bool bRedraw, bool bClosedSpline);

	/**
	 * Executes a transient instance of the PCG graph asynchronously with the specified parameters.
	 * Await the returned result in Python to receive execution messages.
	 *
	 * @param Graph - The PCG graph to execute
	 * @param Params - Key-value parameters to pass to the graph
	 * @return Array of per-node execution messages emitted while running the graph (empty on success with no issues).
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Execute"), Category = "PCG|Graph")
	PCGEDITOR_API UPCGExecuteGraphInstanceAsyncResult* ExecuteTransientGraphAsync(UPCGGraph* Graph, const TMap<FString, FString>& Params);

private:
	TSharedPtr<UE::PCGEditorScripting::FPCGAttributePropertySelectorConverter> SelectorConverter;
};
