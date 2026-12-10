// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGToolsetCustomTypes.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#include "PCGToolset.generated.h"

class UAsyncFunctionResultVoid;

/**
 *  Toolset for building and modifying PCG graphs
 */
UCLASS(BlueprintType)
class UPCGToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	// Graph -----------------------------------------------------------------------------------------------------------
	/**
	 * Creates a new saved PCG graph asset.
	 *
	 * @param Name - Name for the new PCG graph asset (e.g., "PCG_ForestScatter")
	 * @param Path - Content folder path where the asset should be created. Defaults to "/Game/PCG"
	 * @return The created PCG graph
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Graph")
	static UPCGGraph* CreateGraph(const FString& Name, const FString& Path = TEXT("/Game/PCG"));

	// Graph Params -----------------------------------------------------------------------------------------------------
	/**
	 * Returns the complete structure of a PCG graph including all nodes,
	 * connections, exposed parameters, and comment boxes.
	 *
	 * @param Graph - Graph to inspect
	 * @return FPCGGraphStructure with graph name, description, nodes, and edges
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|GraphParams")
	static FPCGGraphStructure GetGraphStructure(const UPCGGraph* Graph);

	/**
	 * Adds one or more graph user parameters to a specific PCG graph, such that they will be overridable in per graph instance.
	 *
	 * @param Graph - Graph to add graph parameter to
	 * @param Params - TArray<FPCGParamDefinition> An array of UStruct for Name, Type, Description, ContainerType (optional) and DefaultValueJson (optional). If user explicitly want special default values the DefaultValueJson MUST be set, otherwise OMIT DefaultValueJson for standard UE default values!
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|GraphParams")
	static bool SetGraphParams(UPCGGraph* Graph, const TArray<FPCGParamDefinition>& Params);

	/**
	 * Removes graph parameters to a specific PCG graph, such that they are not overridable anymore.
	 *
	 * @param Graph - Graph to remove graph parameter(s) from
	 * @param ParamNames - An array of existing param names that will be removed.
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|GraphParams")
	static bool RemoveGraphParams(UPCGGraph* Graph, const TArray<FName>& ParamNames);

	/**
	 * Returns the schema for a PCG Graph's graph parameters
	 *
	 * @param Graph - Graph to get the graph parameters of.
	 * @return FPCGGraphSchema with graph name, params schema (JSON), input/output pins
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|GraphParams")
	static FPCGGraphSchema GetGraphSchema(const UPCGGraph* Graph);

	/**
	 * Returns the description of a PCG graph.
	 *
	 * @param Graph - Graph to get the description of.
	 * @return The graph's description text, or empty string if the graph has no description set.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|GraphParams")
	static FString GetGraphDescription(const UPCGGraph* Graph);

	/**
	 * Set the description of a PCGGraph
	 *
	 * @param Graph - Graph to set description of.
	 * @param Description - New description of graph
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|GraphParams")
	static bool SetGraphDescription(UPCGGraph* Graph, const FString& Description);

	// Graph Instance --------------------------------------------------------------------------------------------------
	/**
	 * Gets all actors with a PCG graph instance in the scene.
	 *
	 * @return Array of FPCGGraphInstanceInfo for all actors with a graph instance
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|GraphInstance")
	static TArray<FPCGGraphInstanceInfo> ListGraphInstances();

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

	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|GraphInstance")
	static FPCGGraphInstanceInfo SpawnGraphInstance(UPCGGraph* Graph, const FString& Name, const FTransform& Transform, const FString& JsonParams = "");

	// Graph Instance Params --------------------------------------------------------------------------------------------
	/**
	 * Schedules generation. Allow editor ticks until the returned result is complete, then inspect Error and Value (captured node diagnostics).
	 * Returns an error if the source is already generating.
	 *
	 * @param ExecutionSource - Object implementing PCGGraphExecutionSource, such as a PCG component.
	 * @return Async result. Node errors can appear in Value even when Error is empty.
	 */
	UFUNCTION(meta = (AICallable, NonTransactableToolCall, AIAccessMode = "Execute"), Category = "PCG|GraphInstanceParams")
	static UPCGExecuteGraphInstanceAsyncResult* ExecuteGraphInstance(UObject* ExecutionSource);

	/**
	 * Returns an async result for the source's current generation, without starting or restarting it. Returns an error if no generation is active.
	 * Inspect Error and Value as with ExecuteGraphInstance once the result completes.
	 * @param ExecutionSource - Object implementing PCGGraphExecutionSource, such as a PCG component.
	 */
	UFUNCTION(meta = (AICallable, NonTransactableToolCall, AIAccessMode = "Read"), Category = "PCG|GraphInstanceParams")
	static UPCGExecuteGraphInstanceAsyncResult* WaitForGraphInstance(UObject* ExecutionSource);

	/**
	 * Gets the graph instance params of a specific actor, actor MUST have a graph instance
	 *
	 * @param PCGVolume - The actor to get graph instance params from
	 * @return FInstancedPropertyBag containing the filtered graph instance parameters
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|GraphInstanceParams")
	static FInstancedPropertyBag GetGraphInstanceParams(const APCGVolume* PCGVolume);

	/**
	 * Sets the graph instance params of a specific actor, actor MUST have a graph instance
	 *
	 * @param PCGVolume - The actor to set graph instance params for
	 * @param JsonParams - JSON string representing JsonObject for the params to set. MUST be in format: {{"property_1_name": "property_1_value"}, ...}
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|GraphInstanceParams")
	static bool SetGraphInstanceParams(const APCGVolume* PCGVolume, const FString& JsonParams);

	/**
	 * Resets the given graph instance params back to the graph's default values. Actor MUST have a graph instance.
	 *
	 * @param PCGVolume - The actor to reset graph instance params for.
	 * @param ParamNames - Names of the parameters to reset.
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|GraphInstanceParams")
	static bool ResetGraphInstanceParams(const APCGVolume* PCGVolume, const TArray<FName>& ParamNames);

	// Nodes ----------------------------------------------------------------------------------------------------------
	/**
	 * Returns a list of available native PCG node type names.
	 *
	 * @return Array of native node type names
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	static TArray<FString> ListNativeNodes();

	/**
	 * Lists the PCG graphs that can be used with the Subgraph native node. Only these graphs should be used with
	 * the Subgraph native node.
	 *
	 * @return Array of graph asset paths that can be used with the Subgraph native node
	*/
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	static TArray<FString> ListAvailableSubgraphs();

	/**
	 * Returns the schema for a PCG node type including input/output pins,
	 * parameters, and their types.
	 *
	 * @param NodeName - Node name
	 * @return FPCGNativeNodeSchema with node name, description, properties schema (JSON), input/output pins
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	static FPCGNativeNodeSchema GetNativeNodeSchema(const FString& NodeName);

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
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static UPCGNode* AddNode(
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
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static UPCGNode* AddSubgraphNode(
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
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static bool UpdateNode(UPCGNode* Node, const FString& JsonParams = FString(), const FString& NodeTitle = FString());

	/**
	 * Change the comment on the specified node.
	 *
	 * @param Node - The node to set the comment on. 
	 * @param NodeComment - The comment attached to the node.
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static bool SetNodeComment(UPCGNode* Node, const FString& NodeComment);
	
	/**
	 * Returns node details including name, position, and all parameter values.
	 *
	 * @param Node - The node to get info from.
	 * @return FPCGNodeInfo with node details including name, position, type, and parameter overrides
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|Nodes")
	static FPCGNodeInfo GetNodeInfo(const UPCGNode* Node);

	/**
	 * Change the position of node. 
	 *
	 * @param Node - The node to modify the position. 
	 * @param XPositionIdx - The X coordinate of the position of the node in the editor. 
	 * @param YPositionIdx - The Y coordinate of the position of the node in the editor.
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static bool RepositionNode(UPCGNode* Node, const int32 XPositionIdx, const int32 YPositionIdx);

	/**
	 * Removes the node from the graph, will also remove edges connected to the node. 
	 *
	 * @param Graph - The graph to remove the node from. 
	 * @param Node - The node to remove. 
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static bool RemoveNode(UPCGGraph* Graph, UPCGNode* Node);

	/**
	 * Add an edge between two nodes connected to the specified pins. 
	 *
	 * @param FromNode - The source node of the edge to add. 
	 * @param FromPinLabel - The label of the source pin of the source node. 
	 * @param ToNode - The destination node of the edge to add. 
	 * @param ToPinLabel - The label of the destination pin of the destination node. 
	 * @return The list of nodes (conversions and/or filters) that were added to allow the connection to work. 
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static TArray<UPCGNode*> ConnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel);


	/**
	 * Removes the edge between two nodes connected to the specified pins. 
	 *
	 * @param FromNode - The source node of the edge to add. 
	 * @param FromPinLabel - The label of the source pin of the source node. 
	 * @param ToNode - The destination node of the edge to add. 
	 * @param ToPinLabel - The label of the destination pin of the destination node.
	 * @return boolean representing success/failed 
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Nodes")
	static bool DisconnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel);

	/** Returns registered execution sources as JSON entries with executionSource, gridSize and gridCoordinates.
	 * Pass a PCG component or execution source to restrict the list to its world and graph instance; omit it to list all registered sources.
	 * Does not generate sources or load cells. Pass a returned source to GetNodeDataView.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "PCG|Data")
	static FString GetExecutionSources(UObject* ExecutionSource = nullptr);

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
	UFUNCTION(meta = (AICallable, NonTransactableToolCall, AIAccessMode = "Write"), Category = "PCG|Data")
	static FString GetNodeDataView(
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
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|CommentBox")
	static FString AddCommentBox(UPCGGraph* Graph, const TArray<UPCGNode*>& Nodes, const FString& Comment, FLinearColor Color = FLinearColor::White);

	/**
	 * Updates an existing comment box with new nodes and value. 
	 *  Note: If the bounding box of the nodes include other nodes, they will be included in the comment.
	 *
	 * @param Graph - Graph to add comment to.
	 * @param CommentId - The unique id of the comment to update.
	 * @param Nodes - The list of nodes to include in the comment box. If empty, the box will keep its current dimensions.
	 * @param Comment - The new comment to put on the comment box. If empty, will keep the same text as it was. Default is empty.
	 * @param Color - The color of the comment box. Defaults to White
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|CommentBox")
	static bool UpdateCommentBox(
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
	 * @return boolean representing success/failed
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|CommentBox")
	static bool RemoveCommentBox(UPCGGraph* Graph, const FString& CommentId);

	/**
	 * Triggers the user to draw a spline in the viewport to be used later in the world building. Waits for the user to be done. 
	 *
	 * @param ActorLabel - The label of the actor created or if bRedraw, the label of the actor to redraw the spline
	 * @param ActorTag - Tag assigned to the actor
	 * @param bRedraw - false: creates a new actor with the spline. true: find an actor with the label, and replaces its spline.
	 * @param bClosedSpline - true: closed spline (region) false: path.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PCG|Other")
	static UAsyncFunctionResultVoid* DrawSpline(const FString& ActorLabel, const FString& ActorTag, bool bRedraw, bool bClosedSpline);
};
