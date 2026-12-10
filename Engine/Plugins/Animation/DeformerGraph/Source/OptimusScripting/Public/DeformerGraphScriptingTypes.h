// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/IntVector.h"
#include "Math/Vector2D.h"

#include "DeformerGraphScriptingTypes.generated.h"

/** One binding of a custom compute kernel, a loop, or the signature of a function or sub-graph. */
USTRUCT(BlueprintType)
struct FDeformerGraphBindingInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	/** "Input" or "Output". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Direction;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DataType;

	/** Data domain, in the same syntax AddKernelBinding accepts. Empty for a single value (parameter). */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DataDomain;

	/** Kernels only: the secondary input group the binding belongs to. Empty for the primary group and for outputs. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Group;

	/** Kernel outputs only: atomic writes are allowed when the data type supports them. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bSupportAtomic = false;

	/** Kernel outputs only: the kernel can also read the output. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bSupportRead = false;

	/** Path of the pin that represents this binding. For a graph signature, the pin on its entry or return node. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString PinPath;
};

/** A setting of a data interface node, edited in the details panel of the graph editor. */
USTRUCT(BlueprintType)
struct FDeformerGraphSettingInfo
{
	GENERATED_BODY()

	/** Name to pass to SetDataInterfaceSetting. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DisplayName;

	/** C++ type of the setting, e.g. "int32" or "TArray<FOptimusAnimAttributeDescription>". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Type;

	/** Value in Unreal text export format. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Value;

	/** True if the value differs from the data interface default. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bIsModified = false;
};

/**
 * A pin on a Deformer Graph node.
 * Kernel input bindings are nested under a grouping pin, so their Name is "<Group>.<Binding>".
 */
USTRUCT(BlueprintType)
struct FDeformerGraphPinInfo
{
	GENERATED_BODY()

	/** Absolute pin path, usable in every function that takes a PinPath. E.g. "UpdateGraph/MyKernel.Primary.Position". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Path;

	/** Pin name, unique within its node. Sub-pins are dot-separated, e.g. "Primary.Position". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DisplayName;

	/** "Input" or "Output". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Direction;

	/** Data type name, as returned by ListDataTypes. Empty for grouping pins. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DataType;

	/** Data domain, in the same syntax AddKernelBinding accepts. Empty for a single value (parameter). */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DataDomain;

	/** True if the pin holds an editable value, which can be changed with SetPinValue. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bHasValue = false;

	/** The pin value in Unreal text export format. Only meaningful when bHasValue is true. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Value;

	/** True for pins that only group other pins and take no connection. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bIsGroup = false;

	/** Paths of the pins directly linked to this pin. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FString> LinkedPinPaths;
};

/** A node in a Deformer Graph. */
USTRUCT(BlueprintType)
struct FDeformerGraphNodeInfo
{
	GENERATED_BODY()

	/** Absolute node path, usable in every function that takes a NodePath. E.g. "UpdateGraph/MyKernel". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Path;

	/** Node name, unique within its graph. Assigned on creation and not necessarily equal to the display name. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DisplayName;

	/** The node type identifier that AddNode accepts to create the same kind of node. See ListNodeTypes. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString NodeType;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Category;

	/** Position in the graph editor, in graph units. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FVector2D Position = FVector2D::ZeroVector;

	/** True for custom compute kernels, which the kernel functions (GetKernelInfo, AddKernelBinding...) accept. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bIsKernel = false;

	/** True for comment nodes, which hold Comment instead of pins. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bIsComment = false;

	/** Text of a comment node. Empty for other nodes. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Comment;

	/** Size of a comment node, in graph units. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FVector2D CommentSize = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FLinearColor CommentColor = FLinearColor::White;

	/** Path of the graph a sub-graph or function reference node runs. Empty for other nodes. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString SubGraphPath;

	/** Path of the other node of a loop. Empty for other nodes. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString PairedNodePath;

	/** Settings of a data interface node. Some settings change the node's pins (e.g. the attributes an animation attribute node reads). */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphSettingInfo> Settings;

	/** Top-level pins, followed by the sub-pins of grouping pins. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphPinInfo> Pins;
};

/** A link from an output pin to an input pin. */
USTRUCT(BlueprintType)
struct FDeformerGraphLinkInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString OutputPinPath;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString InputPinPath;
};

/** The content of one graph of a deformer. */
USTRUCT(BlueprintType)
struct FDeformerGraphGraphInfo
{
	GENERATED_BODY()

	/** Graph path, usable in every function that takes a GraphPath. E.g. "UpdateGraph". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Path;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	/** "Setup", "Update", "Trigger", "Function" or "SubGraph". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString GraphType;

	/** Function and sub-graph signature: inputs are pins of the entry node, outputs pins of the return node. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphBindingInfo> Bindings;

	/** Functions only: category listed by ListNodeTypes. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Category;

	/** Functions only: true if other deformers can call the function. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bIsPublic = false;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphNodeInfo> Nodes;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphLinkInfo> Links;
};

/** A graph of a deformer, without its content. */
USTRUCT(BlueprintType)
struct FDeformerGraphGraphSummary
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Path;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	/** "Setup", "Update", "Trigger", "Function" or "SubGraph". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString GraphType;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	int32 NumNodes = 0;
};

/** A variable of a deformer. Variables are set per deformer instance at runtime. */
USTRUCT(BlueprintType)
struct FDeformerGraphVariableInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DataType;

	/** Default value in Unreal text export format. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DefaultValue;
};

/** A resource of a deformer: a GPU buffer shared between kernels, persistent across frames. */
USTRUCT(BlueprintType)
struct FDeformerGraphResourceInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DataType;

	/** Data domain, in the same syntax AddResource accepts. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DataDomain;

	/** Name of the component binding that sizes the resource. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString ComponentBinding;
};

/** A component binding of a deformer: which component (or host) a group of data interfaces reads from. */
USTRUCT(BlueprintType)
struct FDeformerGraphComponentBindingInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	/** Component source name, as returned by ListComponentSources. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString ComponentSource;

	/** True for the binding to the component the deformer is applied to. Always present, cannot be removed. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bIsPrimary = false;
};

/** Summary of a deformer asset. */
USTRUCT(BlueprintType)
struct FDeformerGraphInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString AssetPath;

	/** "Compiled", "CompiledWithWarnings", "Modified" (needs compiling) or "HasErrors". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Status;

	/** Path of the skeletal mesh used to preview the deformer in the editor. Empty if none. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString PreviewMesh;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphGraphSummary> Graphs;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphVariableInfo> Variables;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphResourceInfo> Resources;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphComponentBindingInfo> ComponentBindings;
};

/** A kind of node that can be added to a graph. */
USTRUCT(BlueprintType)
struct FDeformerGraphNodeTypeInfo
{
	GENERATED_BODY()

	/**
	 * Identifier to pass to AddNode, "<Kind>/<Name>". Kinds:
	 * Node, DataInterface, Constant (a data type), Variable, Resource, ResourceGet, ResourceSet, ComponentBinding,
	 * Function (a function of this deformer by name, or of another one by function graph object path),
	 * SubGraph (a new sub-graph, named Name) and LoopTerminal/Entry (a new loop).
	 * GraphTerminal/Entry, GraphTerminal/Return and LoopTerminal/Return nodes are created with their graph or loop.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString NodeType;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Category;
};

/** A data type usable for pins, kernel bindings, variables or resources. */
USTRUCT(BlueprintType)
struct FDeformerGraphDataTypeInfo
{
	GENERATED_BODY()

	/** Type name to pass to functions that take a DataType. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DisplayName;

	/** HLSL type of the shader value, e.g. "float3". Empty for CPU-only types. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString ShaderType;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bCanBeVariable = false;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bCanBeResource = false;

	/** True if the type can be used for kernel bindings and node pins. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bCanBePin = false;
};

/** A kind of component (or host object) that a component binding can read from. */
USTRUCT(BlueprintType)
struct FDeformerGraphComponentSourceInfo
{
	GENERATED_BODY()

	/** Name to pass to AddComponentBinding. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString DisplayName;

	/** Execution domains this source provides, usable for kernel execution and data domains. E.g. "Vertex", "Triangle". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FString> ExecutionDomains;
};

/** A loop: an entry and a return node running the nodes between them Count times. */
USTRUCT(BlueprintType)
struct FDeformerGraphLoopInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString EntryNodePath;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString ReturnNodePath;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	int32 Count = 1;

	/** Values carried through the loop. PinPath is the input pin on the entry node. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphBindingInfo> Bindings;
};

/** Settings, bindings and source of a custom compute kernel node. */
USTRUCT(BlueprintType)
struct FDeformerGraphKernelInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString NodePath;

	/** Kernel name. Also the HLSL entry point name. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString KernelName;

	/** Execution domain: one invocation per element of this domain, e.g. "Vertex". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString ExecutionDomain;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FIntVector GroupSize = FIntVector(64, 1, 1);

	/** Secondary input groups, in pin order. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FString> InputGroups;

	/** Input bindings (primary group first, then each secondary group), then output bindings, in pin order. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphBindingInfo> Bindings;

	/**
	 * HLSL declarations generated from the bindings, e.g. "float3 ReadPosition(uint VertexIndex);".
	 * These are the functions the kernel source can call.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Declarations;

	/** HLSL kernel source. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Source;

	/** Asset paths of the shader source assets (UComputeSource) the kernel includes, in include order. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FString> AdditionalSources;
};

/** One message produced while compiling a deformer. */
USTRUCT(BlueprintType)
struct FDeformerGraphDiagnostic
{
	GENERATED_BODY()

	/** "Error", "Warning" or "Info". */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Level;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Message;

	/** Path of the node the message is about. Empty if the message is not about a node. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString NodePath;

	/** Source line, as reported by the shader compiler. INDEX_NONE if unknown. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	int32 Line = INDEX_NONE;

	/** Source column, as reported by the shader compiler. INDEX_NONE if unknown. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	int32 Column = INDEX_NONE;
};

/** The result of compiling a deformer, including shader compilation. */
USTRUCT(BlueprintType)
struct FDeformerGraphCompileResult
{
	GENERATED_BODY()

	/** True if the deformer and its shaders compiled without errors (warnings are allowed). False if shader compilation did not finish, as shader errors are then unknown. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bSucceeded = false;

	/** False if shader compilation did not finish within the time limit; shader errors are then missing from Diagnostics. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	bool bShadersCompiled = false;

	/** Deformer status after compilation. Same values as FDeformerGraphInfo::Status. */
	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	TArray<FDeformerGraphDiagnostic> Diagnostics;
};

/** Completes with the result of UDeformerGraphScriptingSubsystem::Compile once shader compilation has finished. */
UCLASS(BlueprintType, MinimalAPI)
class UDeformerGraphCompileAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(FDeformerGraphCompileResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UPROPERTY(BlueprintReadOnly, Category = "Deformer Graph")
	FDeformerGraphCompileResult Value;
};
