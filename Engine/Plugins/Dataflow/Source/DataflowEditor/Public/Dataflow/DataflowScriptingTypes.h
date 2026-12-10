// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/Vector2D.h"

#include "DataflowScriptingTypes.generated.h"

/** A pin of a Dataflow node. */
USTRUCT(BlueprintType)
struct FDataflowPinInfo
{
	GENERATED_BODY()

	/** Absolute pin path, usable in every function that takes a PinPath. E.g. "StaticMeshImport.Collection". */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Path;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Name;

	/** "Input" or "Output". */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Direction;

	/** Dataflow type of the pin, e.g. "float", "FManagedArrayCollection" or "TArray<int32>". AddVariable and AddGraphBinding take the same names. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString DataType;

	/** Paths of the pins linked to this pin. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FString> LinkedPinPaths;
};

/** An editable property of a Dataflow node, as shown in the details panel. */
USTRUCT(BlueprintType)
struct FDataflowPropertyInfo
{
	GENERATED_BODY()

	/** Name to pass to SetNodeProperties. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Name;

	/** C++ type of the property, e.g. "float" or "TArray<int32>". */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Type;

	/** Value in Unreal text export format, which SetNodeProperties accepts back. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Value;

	/** True if the value differs from the one of a new node of the same type. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsModified = false;

	/** True if the details panel shows the property without letting it be edited. SetNodeProperties refuses it. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsReadOnly = false;
};

/** A node of a Dataflow graph, or a comment. */
USTRUCT(BlueprintType)
struct FDataflowNodeInfo
{
	GENERATED_BODY()

	/** Absolute node path, usable in every function that takes a NodePath: "NodeName" in the main graph, "SubGraphName/NodeName" in a sub-graph. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Path;

	/** Node name, unique within its graph. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString DisplayName;

	/** The node type identifier that AddNode accepts to create the same kind of node. See ListNodeTypes. Empty for comments. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString NodeType;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Category;

	/** Path of the graph containing the node: empty for the main graph, the sub-graph name otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString GraphPath;

	/** Position in the graph editor, in graph units. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FVector2D Position = FVector2D::ZeroVector;

	/** True for comment nodes, which hold Comment instead of pins and properties. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsComment = false;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Comment;

	/** Size of a comment node, in graph units. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FVector2D CommentSize = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FLinearColor CommentColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	int32 CommentFontSize = 18;

	/** True if the comment also shows in a bubble when the graph is zoomed out. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bCommentShowBubble = true;

	/** True if the bubble takes the comment color. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bCommentColorBubble = false;

	/** True if moving the comment moves the nodes it contains. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bCommentMovesNodes = true;

	/** Path of the sub-graph a sub-graph call node runs. Empty for other nodes. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString SubGraphPath;

	/** True if AddNodePins can add pins to the node (e.g. the inputs of a merge node). */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bCanAddPins = false;

	/** True if RemoveNodePins can remove pins from the node. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bCanRemovePins = false;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowPropertyInfo> Properties;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowPinInfo> Pins;
};

/** A link from an output pin to an input pin. */
USTRUCT(BlueprintType)
struct FDataflowLinkInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString OutputPinPath;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString InputPinPath;
};

/** A graph of a Dataflow asset, with its nodes and links. */
USTRUCT(BlueprintType)
struct FDataflowGraphInfo
{
	GENERATED_BODY()

	/** Empty for the main graph, the sub-graph name otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Path;

	/** Sub-graphs only: the sub-graph runs once per element of its array input. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsForEach = false;

	/** Nodes and comments, in graph order. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowNodeInfo> Nodes;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowLinkInfo> Links;
};

/** A graph of a Dataflow asset, without its content. */
USTRUCT(BlueprintType)
struct FDataflowGraphSummary
{
	GENERATED_BODY()

	/** Empty for the main graph, the sub-graph name otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Path;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsForEach = false;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	int32 NodeCount = 0;
};

/** A variable of a Dataflow asset. Variable nodes read it ("Variable/<Name>" node type). */
USTRUCT(BlueprintType)
struct FDataflowVariableInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Name;

	/** Dataflow type, as the pins of the nodes reading the variable show it. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString DataType;

	/** Default value in Unreal text export format. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString DefaultValue;
};

/** A Dataflow asset: its graphs and variables. */
USTRUCT(BlueprintType)
struct FDataflowInfo
{
	GENERATED_BODY()

	/** Path of the asset, as the content browser shows it (virtual path). For an embedded graph, the path of the asset embedding it. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString AssetPath;

	/** True if the graph is embedded in another asset (e.g. a cloth asset) rather than being its own asset. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsEmbedded = false;

	/** The main graph first, then the sub-graphs. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowGraphSummary> Graphs;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowVariableInfo> Variables;

	/** Path of the Blueprint actor class the Dataflow editor previews the graph with, empty for none. See SetPreviewBlueprint. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString PreviewBlueprintClass;
};

/** A value an asset generated by a Dataflow graph sets for a variable, of the graph or of its preview Blueprint. */
USTRUCT(BlueprintType)
struct FDataflowOverrideInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Name;

	/** Dataflow type for a graph variable, C++ type for a preview Blueprint variable. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString DataType;

	/** Value in Unreal text export format. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Value;
};

/** What an asset generated by a Dataflow graph keeps about it, besides the graph: the data the asset overrides. */
USTRUCT(BlueprintType)
struct FDataflowInstanceInfo
{
	GENERATED_BODY()

	/** Name of the terminal node the asset is generated from. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Terminal;

	/** The graph variables the asset gives its own value. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowOverrideInfo> VariableOverrides;

	/** The values the asset sets for the variables of the graph's preview Blueprint (e.g. the previewed skeletal mesh). */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowOverrideInfo> PreviewVariables;
};

/** A node type that AddNode can create. */
/** An asset class whose assets can have a Dataflow graph, from ListDataflowAssetClasses. */
USTRUCT(BlueprintType)
struct FDataflowAssetClassInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TObjectPtr<UClass> Class;

	/**
	 * True if CreateAssetWithDataflow can create an asset of the class. Otherwise (e.g. a skeletal mesh, which needs mesh
	 * data) give an existing asset a graph with SetDataflowFromTemplate.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bCanCreate = false;
};

USTRUCT(BlueprintType)
struct FDataflowNodeTypeInfo
{
	GENERATED_BODY()

	/** Identifier to pass to AddNode: a registered node type (e.g. "FAddFloatsDataflowNode"), "SubGraph/<Name>" or "Variable/<Name>". */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString NodeType;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString Category;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString ToolTip;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsDeprecated = false;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bIsExperimental = false;

	/** GetNodeTypeInfo only: true if AddNodePins can add pins to a new node of the type (e.g. the inputs of a select node). */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	bool bCanAddPins = false;

	/** GetNodeTypeInfo only: the pins of a new node of the type, without paths. Some nodes add pins later, from their properties or AddNodePins. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowPinInfo> Pins;

	/** GetNodeTypeInfo only: the editable properties, with the values of a new node of the type. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	TArray<FDataflowPropertyInfo> Properties;
};

/** A Dataflow template registered for an asset class: a Dataflow asset that new graphs of that class can start from. */
USTRUCT(BlueprintType)
struct FDataflowTemplateInfo
{
	GENERATED_BODY()

	/** Path of the template Dataflow asset, which CreateAssetWithDataflow and SetDataflowFromTemplate take. */
	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString TemplatePath;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Dataflow")
	FString ToolTip;
};
