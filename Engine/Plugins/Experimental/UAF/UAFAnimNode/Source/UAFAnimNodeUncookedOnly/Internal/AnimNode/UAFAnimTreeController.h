// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "Math/Color.h"
#include "Misc/Guid.h"
#include "Math/Vector2D.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UObject/Object.h"

#include "UAFAnimTreeController.generated.h"

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

class UEdGraph;
class UEdGraphNode;
class UEdGraphNode_Comment;
class UScriptStruct;
class UUAFAnimTree_EditorData;
class UUAFAnimTreeEdGraph;
class UUAFAnimTreeEdGraphNode;
class UUAFRigVMAsset;
namespace UE::UAF { class UUAFAnimTree; }

/** How serious a compiler message is. */
UENUM(meta = (PythonType))
enum class EUAFAnimTreeMessageSeverity : uint8
{
	/** The anim tree did not compile. */
	Error,
	/** The anim tree compiled, but something in it probably does not work as intended. */
	Warning,
	/** For information only. */
	Info,
};

/** What add_node does when another node already has the name it is given. */
UENUM(meta = (PythonType))
enum class EUAFAnimTreeNameClash : uint8
{
	/** Add the node under a free name made from the one given, such as Blend_1, and return that name. */
	MakeUnique,
	/** Raise, and add nothing. */
	Fail,
	/** Give the existing node the new data, as set_node_data does, and return its name. Its position and links stay. */
	UpdateExisting,
};

/** One problem the last compile reported, as the editor shows it on a node badge or in the compiler results. */
USTRUCT(meta = (PythonType))
struct FUAFAnimTreeCompilerMessage
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	EUAFAnimTreeMessageSeverity Severity = EUAFAnimTreeMessageSeverity::Info;

	/** The node the message is about, or None when it is about the asset as a whole. */
	UPROPERTY(meta = (PythonReadOnly))
	FName NodeName;

	/**
	 * The RigVM graph holding NodeName, such as a function, to pass to asset.get_controller_by_name.
	 * Empty when the node is in the anim tree graph, or there is no node.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	FString GraphName;

	/** The message text. A node's own message calls it "This node". */
	UPROPERTY(meta = (PythonReadOnly))
	FString Message;
};

/** One input pose pin of a node type, see FUAFAnimTreeNodeTypeInfo. */
USTRUCT(meta = (PythonType))
struct FUAFAnimTreeNodeInputInfo
{
	GENERATED_BODY()

	/** The pin's name, as in a link path: "Blend.InputA". */
	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	/** The name the node shows for the pin. */
	UPROPERTY(meta = (PythonReadOnly))
	FString DisplayName;

	/** A node linked to this input must be of this type or one derived from it. The descriptor base takes any node. */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UScriptStruct> AcceptedType;
};

/** One editable property of a node type, see FUAFAnimTreeNodeTypeInfo. */
USTRUCT(meta = (PythonType))
struct FUAFAnimTreeNodePropertyInfo
{
	GENERATED_BODY()

	/** The property's name, for get_editor_property and set_editor_property on the node data. */
	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	/** The name the details panel shows. */
	UPROPERTY(meta = (PythonReadOnly))
	FString DisplayName;

	UPROPERTY(meta = (PythonReadOnly))
	FString Tooltip;

	/** The details panel category. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Category;

	/** The C++ type, such as FBindableFloat, bool or TObjectPtr<UAnimSequence>. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Type;

	/** The value a new node has, as text in the form import_text reads. */
	UPROPERTY(meta = (PythonReadOnly))
	FString DefaultValue;

	/** Takes a constant, or a binding from asset.make_variable_binding or asset.make_function_binding. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bBindable = false;

	/** The node's asset, the one set_node_asset sets and the node shows. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bAsset = false;

	/** For an instanced struct, the type it holds or one derived from it. Null for any other property, or one that takes any struct. */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UScriptStruct> InstancedBaseType;
};

/** What a node type is and what it takes, without making a node of it. See UUAFAnimTreeController::DescribeNodeType. */
USTRUCT(meta = (PythonType))
struct FUAFAnimTreeNodeTypeInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UScriptStruct> Type;

	/** The Python type to build node data with, such as unreal.UAFTwoWayBlendDesc. */
	UPROPERTY(meta = (PythonReadOnly))
	FString PythonType;

	/** The name, category and tooltip the add node menu shows. */
	UPROPERTY(meta = (PythonReadOnly))
	FString DisplayName;

	UPROPERTY(meta = (PythonReadOnly))
	FString Category;

	UPROPERTY(meta = (PythonReadOnly))
	FString Tooltip;

	/** A modifier wraps a single input and changes the pose it produces. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsModifier = false;

	/** The input pose pins, in the order the node shows them. Every node also has a "Pose" output. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FUAFAnimTreeNodeInputInfo> Inputs;

	/** The editable properties, base type's first. Inputs are not among them. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FUAFAnimTreeNodePropertyInfo> Properties;

	/**
	 * The path in the node data of every bindable, including members of structs and arrays: "Alpha", "Curves[i].Value",
	 * where i stands for an array element's index.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> BindablePaths;
};

/**
 * Edits an anim tree's graph from Python: everything the anim tree editor does, addressed by name.
 *
 * Create an anim tree with unreal.UAFAnimTreeLibrary.create_anim_tree_asset(folder, name), where an empty folder makes a
 * transient tree that is never saved.
 *
 * Get its controller with tree.get_anim_tree_controller(). It follows URigVMController's conventions, so a script that
 * edits a RigVM graph reads the same:
 *  - Node data is an anim node descriptor struct, built with the struct's Python type and passed in as it is:
 *        blend = unreal.UAFTwoWayBlendDesc()
 *        blend.set_editor_property('sync_phase', False)
 *        controller.add_node(blend, unreal.Vector2D(0, 0), 'Blend')
 *    Any descriptor type works, including types from other plugins. get_node_data hands a copy back, as an
 *    unreal.InstancedStruct; edit its get_value() and pass it to set_node_data.
 *  - Child poses are links, not data. A descriptor's pose inputs are ignored by add_node and set_node_data; link nodes
 *    with add_link, or build a whole tree of nested descriptors with add_nodes_from_desc.
 *  - Nodes are addressed by name. add_node takes the name to use, made unique, and returns the name it got.
 *    A name that names no node raises, except in get_node, which returns None so it can test whether a node exists.
 *    Names come back as unreal.Name, as in the RigVM API. A Name compares equal to a str; use str() for a set, a dict
 *    key or a string method.
 *  - Pins are addressed by path from the node: "Blend.InputA". The output node is named by get_output_node_name; its pin
 *    is "Result".
 *  - A bindable property reads a variable or function when it holds a binding. Make one with asset.make_variable_binding
 *    or asset.make_function_binding, on the asset that declares the source, and assign it like any other value:
 *        blend.set_editor_property('alpha', tree.make_variable_binding('Speed').get_value())
 *    add_node and set_node_data make a source in another asset public, and add its shared variables as a dependency.
 *  - Each edit is its own undo step, unless it sits inside open_undo_bracket / close_undo_bracket. Pass
 *    setup_undo_redo=False to skip undo for an edit altogether.
 *  - A failed edit raises an error and changes nothing.
 *  - get_selected_nodes reads what the user has selected in an open editor; focus_nodes selects and frames nodes to show
 *    them to the user.
 *  - Edits compile the tree as they are made, or once when an undo bracket closes; compile compiles it now.
 *    get_compiler_messages lists each problem the last compile found, with the node it is on.
 *
 * Variables and functions are edited through the UAF asset API (asset.add_variable, asset.add_function) and the
 * RigVM controllers it hands out (asset.get_controller_by_name).
 *
 * Build a tree in this order, wrapping it in an undo bracket so it is one undo step and compiles once:
 *  1. add_node for each node, or add_nodes_from_desc for a whole tree written as nested descriptors.
 *  2. add_link to link each node's "Pose" to the input it feeds.
 *  3. set_output_pose for the node whose pose the tree produces.
 *  4. layout_graph. add_node puts each node where it is told, at (0, 0) by default, so nodes overlap until laid out.
 *  5. get_compiler_messages, to check what the compile found.
 * Repeating a step is safe: add_link and set_output_pose succeed when the link is already there, and add_node with
 * if_name_taken=unreal.UAFAnimTreeNameClash.UPDATE_EXISTING updates the node a name already names rather than adding
 * another.
 *
 * Or read and write the whole tree, or the part of it feeding one node, as a single nested descriptor:
 *        blend = controller.get_subtree_desc('Blend').get_value()
 *        clip_a = blend.get_editor_property('input_a').get_editor_property('base_node').get_value()
 *        blend.set_editor_property('sync_phase', False)
 *        controller.set_subtree_desc(blend, 'Blend')
 * Each descriptor's node_name says which node it came from, and names the node set_subtree_desc builds for it.
 */
UCLASS(MinimalAPI)
class UUAFAnimTreeController : public UObject
{
	GENERATED_BODY()

public:
	// UObject interface
	UE_API virtual void BeginDestroy() override;

	// Graph access

	/** The anim tree this controller edits. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API UE::UAF::UUAFAnimTree* GetAnimTree() const;

	/** The graph this controller edits. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API UEdGraph* GetGraph() const;

	/** The node with the given name, or null. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API UEdGraphNode* GetNode(FName InNodeName) const;

	/** The names of the graph's anim nodes, optionally with its comments. The output node is not included. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> GetNodeNames(bool bIncludeComments = false) const;

	/** The name of the output node, whose "Result" pin takes the pose the tree produces. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FName GetOutputNodeName() const;

	/** Every descriptor type that can be placed in an anim tree, including types defined by plugins. describe_node_type says what each is. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<UScriptStruct*> GetAvailableNodeTypes() const;

	/**
	 * Describes a descriptor type without making a node of it: its Python type, its add node menu entry, its inputs, and
	 * its properties with their defaults, which of them take bindings and which is its asset.
	 *
	 * @param InNodeType	A descriptor type, such as unreal.UAFTwoWayBlendDesc.static_struct() or one of GetAvailableNodeTypes.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FUAFAnimTreeNodeTypeInfo DescribeNodeType(UScriptStruct* InNodeType) const;

	/** A node's descriptor type, or null for a node that is not an anim node, such as the output node or a comment. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API UScriptStruct* GetNodeType(FName InNodeName) const;

	/** The title a node shows the user, such as "Two Way Blend", or a comment's text. Several nodes can share a title. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FString GetNodeTitle(FName InNodeName) const;

	/** The asset a node plays or uses, the one set_node_asset sets. Null when it has none, or its type takes none. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API UObject* GetNodeAsset(FName InNodeName) const;

	/** A node's pose pins: its inputs in the order the node shows them, then its "Pose" output. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> GetPinNames(FName InNodeName) const;

	/** The path of the pin linked to a pin, or empty when it is not linked. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FString GetLinkedPin(const FString& InPinPath) const;

	/** The node linked to the output node, whose pose the tree produces. None when nothing is linked. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FName GetOutputPoseNode() const;

	/** Where a node sits in the graph. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FVector2D GetNodePosition(FName InNodeName) const;

	/** Whether a node takes part in the compiled tree. A disabled node passes its first input straight through. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool IsNodeEnabled(FName InNodeName) const;

	/** The nodes a comment box contains, by the rule the graph editor uses: the whole node lies inside the comment. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> GetNodesInComment(FName InCommentName) const;

	// Nodes

	/**
	 * Adds a node holding a descriptor and returns its name, or None on failure. The descriptor's pose inputs are
	 * cleared; link nodes to them with AddLink.
	 *
	 * @param InNodeData	The node's descriptor, of any type GetAvailableNodeTypes lists. From Python, the descriptor
	 *						struct itself: unreal.UAFTwoWayBlendDesc().
	 * @param InNodeName		The name to give the node. Empty to use the descriptor's node_name, or a name made from its
	 *							type when that is None. get_node_data returns a descriptor with node_name set, so
	 *							add_node(get_node_data('Blend')) asks for the name 'Blend'.
	 * @param InIfNameTaken	What to do when another node has the name asked for. By default the new node gets a free
	 *							name made from it, so use the name returned.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FName AddNode(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InNodeData, const FVector2D& InPosition = FVector2D::ZeroVector, const FString& InNodeName = TEXT(""), EUAFAnimTreeNameClash InIfNameTaken = EUAFAnimTreeNameClash::MakeUnique, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	 * Adds a node for a descriptor and for every descriptor nested in its pose inputs, linked as they nest, and lays
	 * them out with the root at InPosition. Returns their names, the root's first, or nothing on failure.
	 *
	 * A pose input of type FUAFAnimNodeDescEx holds its child in base_node, with any modifiers in modifier_nodes.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> AddNodesFromDesc(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InNodeData, const FVector2D& InPosition = FVector2D::ZeroVector, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	 * A subtree as one descriptor: what it compiles to, with each pose input holding the descriptor of the node feeding
	 * it, and each descriptor's node_name naming its node. Read it with get_value(), edit it, and hand it back to
	 * set_subtree_desc. Changes nothing.
	 *
	 * A FUAFAnimNodeDescEx input holds its child in base_node only, with no baked copy.
	 * Raises when the subtree does not compile to a tree, such as when a node feeds two inputs, and when it holds a
	 * disabled node, which a descriptor cannot hold.
	 *
	 * @param InRootNodeName	The node to read from. None, or the output node, for the node feeding the output; the
	 *							result is then empty when nothing does.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> GetSubtreeDesc(FName InRootNodeName = NAME_None) const;

	/**
	 * Replaces a subtree with the nodes a descriptor builds, as pasting a descriptor copied from the details panel
	 * does: removes the root and every node feeding it, builds a node for the descriptor and each one nested in its
	 * pose inputs, links the new root where the old one was linked, and lays the new nodes out. Returns their names, the
	 * root's first, or nothing on failure.
	 *
	 * Each node is named after its descriptor's node_name, made unique if taken; the removed nodes' names are free to
	 * take. A descriptor without one is named after its type.
	 *
	 * @param InRootNodeName	The node to replace. None, or the output node, for the node feeding the output, or to
	 *							link the output when nothing does.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> SetSubtreeDesc(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InDesc, FName InRootNodeName = NAME_None, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Adds a node that plays or evaluates an asset - a sequence, blend space, another anim tree - as dropping it on the graph does. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FName AddNodeFromAsset(UObject* InAsset, const FVector2D& InPosition = FVector2D::ZeroVector, const FString& InNodeName = TEXT(""), bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** A copy of a node's descriptor. Its pose inputs are empty: they are links. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> GetNodeData(FName InNodeName) const;

	/**
	 * Replaces a node's descriptor. A descriptor of another type changes the node's type, keeping links on the pose
	 * inputs the new type also has. The descriptor's pose inputs are ignored, and so is its node_name: use RenameNode.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetNodeData(FName InNodeName, const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InNodeData, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	 * Changes a node's descriptor type, as the editor's type picker does. Properties with the same name and type keep
	 * their values, and links on inputs the new type also has are kept.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetNodeType(FName InNodeName, UScriptStruct* InNodeType, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Points a node at another asset, changing its type if the asset needs a different one, as the node's asset picker does. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetNodeAsset(FName InNodeName, UObject* InAsset, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	 * Removes a node. With bPreserveConnections, whatever fed the node's first linked input is linked to whatever the
	 * node fed, as deleting a node in the editor does.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool RemoveNode(FName InNodeName, bool bPreserveConnections = false, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Removes several nodes in one step. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool RemoveNodes(const TArray<FName>& InNodeNames, bool bPreserveConnections = false, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Renames a node and returns the name it got, which is made unique. None on failure. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FName RenameNode(FName InNodeName, const FString& InNewName, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Enables or disables a node. A disabled node passes its first input straight through when the tree compiles. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetNodeEnabled(FName InNodeName, bool bInEnabled, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Shows all of a node's properties on the node, or only those tagged to show there. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetNodePropertiesExpanded(FName InNodeName, bool bInExpanded, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Nodes and the links between them as text, as copying them in the editor does. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FString ExportNodesToText(const TArray<FName>& InNodeNames) const;

	/**
	 * Creates nodes from text around a position, as pasting in the editor does, and returns their names. Takes copied
	 * nodes, a copied descriptor, or asset paths.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> ImportNodesFromText(const FString& InText, const FVector2D& InPosition = FVector2D::ZeroVector, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Copies nodes, with the links between them, offset from where they are. Returns the names of the copies. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> DuplicateNodes(const TArray<FName>& InNodeNames, const FVector2D& InOffset = FVector2D(50.f, 50.f), bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	// Links

	/**
	 * Links an output pose pin to an input: AddLink("Clip.Pose", "Blend.InputA"). A pose feeds one input only, so an
	 * existing link on either pin is replaced: an output already linked elsewhere is moved, leaving that input empty.
	 * Linking pins that are already linked to each other changes nothing and succeeds, so an edit can be repeated.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool AddLink(const FString& InOutputPinPath, const FString& InInputPinPath, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Whether AddLink would succeed. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool CanAddLink(const FString& InOutputPinPath, const FString& InInputPinPath) const;

	/** Why AddLink would fail, or empty when it would succeed. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FString GetAddLinkError(const FString& InOutputPinPath, const FString& InInputPinPath) const;

	/** Removes the link between two pins. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool BreakLink(const FString& InOutputPinPath, const FString& InInputPinPath, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Removes every link on a pin. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool BreakAllLinks(const FString& InPinPath, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Makes a node's pose what the tree produces, by linking it to the output node. None unlinks the output. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetOutputPose(FName InNodeName, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	// Positions and comments

	/** Moves a node. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetNodePosition(FName InNodeName, const FVector2D& InPosition, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Adds a comment box and returns its name, or None on failure. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FName AddCommentNode(const FString& InCommentText, const FVector2D& InPosition = FVector2D::ZeroVector, const FVector2D& InSize = FVector2D(400.f, 300.f), const FLinearColor& InColor = FLinearColor::White, const FString& InNodeName = TEXT(""), bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Adds a comment box around some nodes and returns its name, or None on failure. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API FName AddCommentAroundNodes(const FString& InCommentText, const TArray<FName>& InNodeNames, const FLinearColor& InColor = FLinearColor::White, float InPadding = 50.0f, const FString& InNodeName = TEXT(""), bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Changes the text of a comment box. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetCommentText(FName InCommentName, const FString& InCommentText, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Changes the color of a comment box. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetCommentColor(FName InCommentName, const FLinearColor& InColor, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Resizes a comment box. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetCommentSize(FName InCommentName, const FVector2D& InSize, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	// Layout

	/**
	 * Arranges every node feeding the output node, leaves on the left. Nodes left covered are moved out of the way and
	 * comment boxes refitted around what they held. Uses the sizes nodes are drawn at when the graph is open, and
	 * estimates them from the nodes' contents when it is not.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool LayoutGraph(bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/** Arranges every node feeding a node, leaving that node where it is. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool LayoutSubtree(FName InRootNodeName, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	// Selection

	/** Selects nodes in the graph editor showing this graph, replacing the selection. Does nothing when the graph is not open. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool SetNodeSelection(const TArray<FName>& InNodeNames);

	/** The nodes the user has selected in the graph editor showing this graph, by name. Empty when the graph is not open. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FName> GetSelectedNodes() const;

	/**
	 * Shows nodes to the user: selects them in the graph editor showing this graph, replacing the selection, and frames
	 * them. False when the graph is not open; open it with unreal.get_editor_subsystem(unreal.AssetEditorSubsystem)
	 * .open_editor_for_assets([asset]).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool FocusNodes(const TArray<FName>& InNodeNames);

	// Undo and compile

	/**
	 * Starts gathering the edits that follow into one undo step.
	 * Brackets nest.
	 * Close or cancel every bracket in a finally block, since a failed edit raises.
	 * A bracket still open at the next editor tick is closed with a warning, and keeps its edits.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool OpenUndoBracket(const FString& InTitle);

	/** Ends the innermost undo bracket. The outermost one ending makes its edits one undo step, and compiles once. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool CloseUndoBracket();

	/**
	 * Ends the innermost undo bracket and reverts every edit made since the outermost one opened.
	 * Raises when the outermost bracket sits inside another transaction, which cannot be partly undone.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool CancelUndoBracket();

	/**
	 * Compiles the anim tree now. Edits compile it as they are made, so this is only needed when auto-recompile is off.
	 * False when the compile reported errors; get_compiler_messages says what they were.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API bool Compile();

	/**
	 * Every message the last compile reported, in the order the compiler reported them: node badges, binding and
	 * function problems, and problems with the asset as a whole. Edits since that compile can add node messages, such as
	 * a link dropped by a type change, and those come last.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	UE_API TArray<FUAFAnimTreeCompilerMessage> GetCompilerMessages() const;

	/**
	 * Python commands that rebuild this anim tree, or some of its nodes, written as a script would be:
	 * - the variables and functions the tree declares, which bindings read
	 * - each node from the output inward, its data built with set_editor_property, and bindings with
	 *   make_variable_binding or make_function_binding; what Python cannot spell is imported as text
	 * - the links between the nodes written, the output pose, then comments
	 * Run them in order in one namespace, in which asset is the anim tree to build in. Each node's name is kept in a
	 * variable, so the commands still link the right nodes when a name is taken and made unique. Bindings to this tree's
	 * variables and functions read from the tree the commands run on; sources in other assets must exist.
	 *
	 * @param InNodeNames			The nodes and comments to write, such as get_selected_nodes(). Empty for the whole tree.
	 *								The output pose is set only when they hold the output node, see get_output_node_name.
	 * @param bIncludeFunctions		Whether to write the variables and functions the tree declares. False to copy nodes into
	 *								a tree that has them, such as this one.
	 */
	UFUNCTION(meta = (PythonCallable, CPP_Default_InNodeNames = "()"), Category = "UAF|AnimTree")
	UE_API TArray<FString> GeneratePythonCommands(const TArray<FName>& InNodeNames = TArray<FName>(), bool bIncludeFunctions = true) const;

private:
	friend class UUAFAnimTree_EditorData;

	struct FEditScope;

	UUAFAnimTree_EditorData* GetEditorData() const;
	UUAFAnimTreeEdGraph* GetAnimTreeGraph() const;

	/**
	 * The root of the subtree InRootNodeName names, see GetSubtreeDesc, which is null when nothing feeds the output, and
	 * the input its root feeds, if any. False, having reported an error, when there is no such subtree.
	 */
	bool FindSubtreeRoot(FName InRootNodeName, UUAFAnimTreeEdGraphNode*& OutRoot, UEdGraphPin*& OutConsumer) const;

	/** The anim node with the given name, reporting an error when there is none. */
	UUAFAnimTreeEdGraphNode* FindAnimNodeChecked(FName InNodeName) const;

	/** Any node with the given name, reporting an error when there is none. */
	UEdGraphNode* FindNodeChecked(FName InNodeName) const;

	/** The comment with the given name, reporting one error when there is none or the node is not a comment. */
	UEdGraphNode_Comment* FindCommentChecked(FName InCommentName) const;

	/**
	 * Whether InNodeData holds a descriptor type a node can be made of, reporting an error when not. Script can pass a
	 * struct of any type for a TInstancedStruct, so the base is checked here rather than trusted.
	 */
	static bool ValidateNodeData(const FInstancedStruct& InNodeData);

	/** The node name to use, from what the caller asked for or the node type, made unique. None with an error when invalid. */
	FName ResolveNewNodeName(const FString& InRequestedName, const FString& InFallbackBaseName) const;

	/** Creates a named node holding Desc, inside the caller's edit scope. */
	UUAFAnimTreeEdGraphNode* SpawnNode(const FInstancedStruct& InDesc, const FVector2D& InPosition, FName InNodeName);

	/** Replaces a node's descriptor with an edited copy, inside the caller's edit scope. */
	void CommitNodeData(UUAFAnimTreeEdGraphNode& InNode, const FInstancedStruct& InNewData);

	/**
	 * Makes the variables and functions that InNodeData's bindings read from other assets public, and adds the shared
	 * variables they live in as dependencies, as binding through the details panel does. Inside the caller's edit scope.
	 */
	void ShareBindingSources(const FInstancedStruct& InNodeData, bool bSetupUndoRedo);

	/**
	 * Whether this tree can read every variable InNodeData's bindings read from other assets, reporting an error when not.
	 * Checked before the edit, since ShareBindingSources changes the other assets.
	 */
	bool CanShareBindingSources(const FInstancedStruct& InNodeData) const;

	/**
	 * Runs the layout from InRoot with the best node sizes available, inside the caller's edit scope.
	 * With bInNewSubtree, InRoot heads nodes just built, so comments are not refitted and covered nodes stay put.
	 */
	void RunLayout(UEdGraphNode& InRoot, bool bInNewSubtree);

	/** Prints a command as Python, prefixed with the call that gets this controller, and InSetup before that. */
	void PrintPythonCommand(const FString& InCommand, TConstArrayView<FString> InSetup = {}) const;

	/** Reports a scripting error. */
	static void ReportError(const FString& InMessage);

	/**
	 * Undoes the outermost bracket's own transaction after a cancel, reporting an error when it cannot.
	 * True when there was nothing to revert, because the bracket recorded no change.
	 */
	bool RevertUndoBracketTransaction(bool bInTransacted);

	/** Closes brackets a script left open, keeping their edits, with a warning. */
	void CloseDanglingUndoBrackets();

	/**
	 * Forgets every open bracket without closing it against the editor data, for when there is none to close against.
	 * Returns how many editor transactions the brackets opened, which the caller must end.
	 */
	int32 AbandonUndoBrackets();

	/** Open undo brackets, innermost last: whether each opened an editor transaction. */
	TArray<bool> UndoBrackets;

	/** Whether CancelUndoBracket was called on a bracket still open, so the outermost should revert when it closes. */
	bool bUndoBracketCancelled = false;

	/** The outermost bracket's transaction, or invalid when the bracket sits inside another transaction. */
	FGuid UndoBracketTransactionId;

	/** Closes brackets still open on the next tick, set while any bracket is open. */
	FTSTicker::FDelegateHandle DanglingUndoBracketTicker;
};

#undef UE_API
