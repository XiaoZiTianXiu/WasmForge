// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Math/Color.h"
#include "Math/IntVector.h"
#include "Math/Vector2D.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "UObject/ObjectKey.h"

#include "DeformerGraphScriptingTypes.h"

#include "DeformerGraphScriptingSubsystem.generated.h"

#define UE_API OPTIMUSSCRIPTING_API

class UOptimusDeformer;
class USkeletalMesh;

/**
 * Builds, edits, inspects and compiles Deformer Graph assets (UOptimusDeformer).
 *
 * A deformer contains graphs (UpdateGraph always exists; SetupGraph and trigger graphs are optional),
 * variables, resources and component bindings. Graphs contain nodes linked through pins.
 *
 * Graphs, nodes and pins are addressed by path:
 * - Graph: "UpdateGraph"
 * - Node:  "UpdateGraph/NodeName", where NodeName is the node's name, not its display name
 * - Pin:   "UpdateGraph/NodeName.PinName", sub-pins dot-separated, e.g. "UpdateGraph/MyKernel.Primary.Position"
 *
 * Node types are "<Kind>/<Name>" identifiers from ListNodeTypes, e.g. "DataInterface/OptimusSkinnedMeshDataInterface".
 *
 * Data domains: "" for a single value (parameter), "Vertex" for one value per vertex, "Vertex.Bone" for several
 * dimensions, "Vertex x 2" for a multiplier, "'Triangle * 3'" for an expression.
 *
 * Every change is one undo step. Errors raise, with a message starting with "[Code:Argument]". Assets are not saved.
 *
 * Every function is both PythonCallable and an MCP tool (AICallable), registered with the toolset registry when it is loaded.
 */
UCLASS(MinimalAPI)
class UDeformerGraphScriptingSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	// UEditorSubsystem
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;

	// IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;

	// Assets

	/**
	 * Creates a deformer asset with an empty UpdateGraph and the primary component binding.
	 * @param AssetPath Path of the new asset, e.g. "/Game/Deformers/DG_Inflate". Virtual paths are accepted.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API UOptimusDeformer* CreateDeformer(const FString& AssetPath);

	/** Returns the compile status, graphs, variables, resources and component bindings of a deformer. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API FDeformerGraphInfo GetDeformerInfo(UOptimusDeformer* Deformer);

	/** @param PreviewMesh The mesh the editor previews the deformer on. Null clears it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetPreviewMesh(UOptimusDeformer* Deformer, USkeletalMesh* PreviewMesh);

	// Discovery

	/**
	 * Lists the node types that can be added to the deformer's graphs, including nodes reading its own
	 * variables, resources, component bindings and functions.
	 * @param Filter Case-insensitive text matched against the type, display name and category. Empty lists everything.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API TArray<FDeformerGraphNodeTypeInfo> ListNodeTypes(UOptimusDeformer* Deformer, const FString& Filter);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API TArray<FDeformerGraphDataTypeInfo> ListDataTypes();

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API TArray<FDeformerGraphComponentSourceInfo> ListComponentSources();

	// Graphs

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API FDeformerGraphGraphInfo GetGraphInfo(UOptimusDeformer* Deformer, const FString& GraphPath);

	/**
	 * @param GraphType "Setup" (runs once when the deformer is applied; at most one) or "Trigger" (runs when triggered from gameplay).
	 * @param GraphName Name of a trigger graph. Ignored for "Setup".
	 * @return Path of the new graph.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddGraph(UOptimusDeformer* Deformer, const FString& GraphType, const FString& GraphName);

	/**
	 * Renames a trigger graph, function graph or sub-graph. The setup and update graphs keep their names.
	 * @return New path of the graph.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString RenameGraph(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& NewName);

	/** Removes a graph and its nodes. The update graph cannot be removed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveGraph(UOptimusDeformer* Deformer, const FString& GraphPath);

	// Functions and sub-graphs

	/**
	 * Turns a sub-graph into a function graph of the deformer, and the sub-graph node into a node calling it.
	 * Function graphs are read-only: build a function as a sub-graph ("SubGraph/<Name>" node), then convert it.
	 * @param NodePath Path of the sub-graph node.
	 * @param FunctionName Name of the function. Must not be taken by another graph.
	 * @param Category Category ListNodeTypes lists the function under.
	 * @param bIsPublic If true, other deformers can call the function.
	 * @return The node calling the function, which replaces the sub-graph node. Its SubGraphPath is the function graph.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FDeformerGraphNodeInfo ConvertSubGraphToFunction(UOptimusDeformer* Deformer, const FString& NodePath, const FString& FunctionName, const FString& Category, bool bIsPublic);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetFunctionSettings(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& Category, bool bIsPublic);

	/**
	 * Adds a binding to the signature of a sub-graph: a pin on its entry node (input) or return node (output),
	 * and on the node that runs it.
	 * @param Direction "Input" or "Output".
	 * @param BindingName Made unique if needed.
	 * @param DataDomain "" for a parameter, which only inputs can be.
	 * @return Path of the new pin on the entry or return node.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddGraphBinding(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& Direction, const FString& BindingName, const FString& DataType, const FString& DataDomain);

	/** Removes a binding from the signature of a sub-graph, with its pins and links. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveGraphBinding(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& BindingName);

	// Nodes

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API FDeformerGraphNodeInfo GetNodeInfo(UOptimusDeformer* Deformer, const FString& NodePath);

	/**
	 * Adds a node. Data interface nodes read from the primary component binding unless a component binding node is linked to them.
	 * Use AddKernel for custom compute kernels and AddComment for comments.
	 * @param NodeType Node type from ListNodeTypes, e.g. "DataInterface/OptimusSkinnedMeshDataInterface".
	 * @param Position Graph editor position, layout only.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FDeformerGraphNodeInfo AddNode(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& NodeType, FVector2D Position);

	/**
	 * Adds a custom compute kernel with no bindings and an empty source.
	 * @param KernelName HLSL entry point name; must be a valid HLSL identifier.
	 * @param ExecutionDomain Domain from ListComponentSources, e.g. "Vertex": the kernel runs once per element of it.
	 *        A quoted expression, e.g. "'Vertex * 2'" or "'1'", sets the number of invocations directly.
	 * @param Position Graph editor position, layout only.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FDeformerGraphNodeInfo AddKernel(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& KernelName, const FString& ExecutionDomain, FVector2D Position);

	/**
	 * @param Position Top-left corner of the comment box, in graph units.
	 * @param Size Size of the comment box, in graph units.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FDeformerGraphNodeInfo AddComment(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& Comment, FVector2D Position, FVector2D Size, FLinearColor Color);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetComment(UOptimusDeformer* Deformer, const FString& NodePath, const FString& Comment);

	/** Removes nodes and their links, as one undo step. Nothing is removed if any path is invalid. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveNodes(UOptimusDeformer* Deformer, const TArray<FString>& NodePaths);

	/** @param Position Graph editor position, layout only. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetNodePosition(UOptimusDeformer* Deformer, const FString& NodePath, FVector2D Position);

	/**
	 * Sets a setting of a data interface node, as listed in FDeformerGraphNodeInfo::Settings. The node's pins are
	 * recreated if the setting defines them, which removes the links of pins that no longer exist.
	 * @param Value Unreal text export format, e.g. the Value of the same setting on another node.
	 * @return The node, with its updated pins.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FDeformerGraphNodeInfo SetDataInterfaceSetting(UOptimusDeformer* Deformer, const FString& NodePath, const FString& SettingName, const FString& Value);

	// Links and values

	/** Links an output pin to an input pin, replacing the input pin's existing link if any. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void AddLink(UOptimusDeformer* Deformer, const FString& OutputPinPath, const FString& InputPinPath);

	/**
	 * Adds a pin to a node that supports it (a kernel adds a binding) with the name, type and data domain of
	 * SourcePinPath, and links the two. The new pin is an input if the source is an output, and the reverse.
	 * @return Path of the new pin. Its name is made unique if needed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddLinkWithNewPin(UOptimusDeformer* Deformer, const FString& SourcePinPath, const FString& TargetNodePath);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveLink(UOptimusDeformer* Deformer, const FString& OutputPinPath, const FString& InputPinPath);

	/** @return Number of links removed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API int32 RemoveAllLinks(UOptimusDeformer* Deformer, const FString& PinPath);

	/**
	 * Sets the value of a pin whose FDeformerGraphPinInfo::bHasValue is true.
	 * @param Value Unreal export text, e.g. "1.5" or "(X=1.0,Y=0.0,Z=0.0)".
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetPinValue(UOptimusDeformer* Deformer, const FString& PinPath, const FString& Value);

	// Kernels

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API FDeformerGraphKernelInfo GetKernelInfo(UOptimusDeformer* Deformer, const FString& NodePath);

	/** @param KernelName HLSL entry point name; must be a valid HLSL identifier. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetKernelName(UOptimusDeformer* Deformer, const FString& NodePath, const FString& KernelName);

	/**
	 * Sets the HLSL source. Errors in it are only reported by Compile.
	 * @param Source Can call the functions in FDeformerGraphKernelInfo::Declarations; the invocation index is "Index".
	 *        Put the kernel body in a KERNEL {} block when the source also declares other functions.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetKernelSource(UOptimusDeformer* Deformer, const FString& NodePath, const FString& Source);

	/**
	 * Sets the shader source assets the kernel includes before its own source, e.g. to share HLSL functions between kernels.
	 * @param SourcePaths Asset paths of UComputeSource assets (e.g. Deformer Graph Source assets), in include order. Empty clears the list.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetKernelAdditionalSources(UOptimusDeformer* Deformer, const FString& NodePath, const TArray<FString>& SourcePaths);

	/** @param ExecutionDomain Domain from ListComponentSources, e.g. "Vertex", or a quoted expression, e.g. "'1'". */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetKernelExecutionDomain(UOptimusDeformer* Deformer, const FString& NodePath, const FString& ExecutionDomain);

	/** @param GroupSize Threads per thread group, each component at least 1. A total divisible by 32 is best. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetKernelGroupSize(UOptimusDeformer* Deformer, const FString& NodePath, FIntVector GroupSize);

	/**
	 * Adds a binding and its pin. An input named "Position" gives the source a ReadPosition function,
	 * an output a WritePosition function; an input in group "Source" a Source::ReadPosition function.
	 * @param Direction "Input" or "Output".
	 * @param BindingName Must be a valid HLSL identifier. Made unique if needed.
	 * @param DataDomain "" for a parameter. Output bindings need a data domain.
	 * @param Group Input bindings only: a secondary input group from AddKernelInputGroup. Empty for the primary group.
	 * @return Path of the new pin.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddKernelBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& Direction, const FString& BindingName, const FString& DataType, const FString& DataDomain, const FString& Group = TEXT(""));

	/** Removes a binding, with its pin and links. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveKernelBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName);

	/**
	 * Sets the options of an output binding.
	 * @param bSupportAtomic Allow atomic writes when the data type supports them.
	 * @param bSupportRead Let the kernel read the output too.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetKernelBindingOptions(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName, bool bSupportAtomic, bool bSupportRead);

	/**
	 * Adds a secondary input group: inputs read from another component binding than the kernel's primary group,
	 * declared in the HLSL namespace GroupName.
	 * @param GroupName Must be a valid HLSL identifier. Made unique if needed.
	 * @return Final name of the group.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddKernelInputGroup(UOptimusDeformer* Deformer, const FString& NodePath, const FString& GroupName);

	/** Removes a secondary input group, with its bindings, pins and links. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveKernelInputGroup(UOptimusDeformer* Deformer, const FString& NodePath, const FString& GroupName);

	/**
	 * Renames a secondary input group, which is also the HLSL namespace of its bindings. Links are kept.
	 * @param NewName Must be a valid HLSL identifier. Made unique if needed.
	 * @return Final name of the group.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString RenameKernelInputGroup(UOptimusDeformer* Deformer, const FString& NodePath, const FString& GroupName, const FString& NewName);

	// Loops

	/** @param NodePath Path of the entry or the return node of the loop. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Deformer Graph")
	UE_API FDeformerGraphLoopInfo GetLoopInfo(UOptimusDeformer* Deformer, const FString& NodePath);

	/** @param Count Number of iterations, at least 1. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetLoopCount(UOptimusDeformer* Deformer, const FString& NodePath, int32 Count);

	/**
	 * Adds a value carried through the loop: an input and an output pin on both loop nodes.
	 * @param BindingName Made unique if needed.
	 * @param DataDomain A data domain, e.g. "Vertex": a loop carries a value per element.
	 * @return Path of the new input pin on the entry node.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddLoopBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName, const FString& DataType, const FString& DataDomain);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveLoopBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName);

	// Bindings of kernels, loops and sub-graph signatures, edited in place as the details panel does

	/**
	 * Renames a binding and its pins. Links are kept.
	 * @param PinPath The PinPath of the binding in GetKernelInfo, GetLoopInfo or GetGraphInfo. For a sub-graph, the pin
	 *        on a node that runs it works too; for a loop, the binding's pin on either loop node.
	 * @param NewName Must be a valid HLSL identifier. Made unique if needed.
	 * @return Path of the renamed pin.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString RenameBinding(UOptimusDeformer* Deformer, const FString& PinPath, const FString& NewName);

	/**
	 * Sets the data type of a binding and its pins, which removes their links.
	 * @param PinPath As for RenameBinding.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetBindingDataType(UOptimusDeformer* Deformer, const FString& PinPath, const FString& DataType);

	/**
	 * Sets the data domain of a binding and its pins, which removes the links the new data domain is incompatible with.
	 * @param PinPath As for RenameBinding.
	 * @param DataDomain "" for a parameter, which only kernel inputs and sub-graph inputs can be.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetBindingDataDomain(UOptimusDeformer* Deformer, const FString& PinPath, const FString& DataDomain);

	// Variables

	/**
	 * Adds a variable, set per deformer instance at runtime and read with "Variable/<Name>" nodes.
	 * @param DefaultValue Unreal export text. Empty keeps the type default.
	 * @return Final name, made unique if needed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddVariable(UOptimusDeformer* Deformer, const FString& VariableName, const FString& DataType, const FString& DefaultValue);

	/** @return Final name, made unique if needed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString RenameVariable(UOptimusDeformer* Deformer, const FString& VariableName, const FString& NewName);

	/** Changes the type, which resets the default value and removes links the new type cannot keep. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetVariableDataType(UOptimusDeformer* Deformer, const FString& VariableName, const FString& DataType);

	/** @param DefaultValue Unreal export text. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetVariableDefaultValue(UOptimusDeformer* Deformer, const FString& VariableName, const FString& DefaultValue);

	/** Removes a variable and every node reading it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveVariable(UOptimusDeformer* Deformer, const FString& VariableName);

	// Resources

	/**
	 * Adds a resource: a GPU buffer kernels write and read, kept between frames, accessed with
	 * "Resource/<Name>", "ResourceGet/<Name>" and "ResourceSet/<Name>" nodes.
	 * @param DataDomain Empty keeps the default domain.
	 * @return Final name, made unique if needed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddResource(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& DataType, const FString& DataDomain);

	/** @return Final name, made unique if needed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString RenameResource(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& NewName);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetResourceDataType(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& DataType);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetResourceDataDomain(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& DataDomain);

	/**
	 * Sets the component binding that sizes a resource, which also resets its data domain to the binding's first
	 * execution domain: set the data domain afterwards.
	 * @param BindingName Name of an existing component binding.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetResourceComponentBinding(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& BindingName);

	/** Removes a resource and every node accessing it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveResource(UOptimusDeformer* Deformer, const FString& ResourceName);

	// Component bindings

	/**
	 * Adds a binding to another component of the actor than the one the deformer is applied to.
	 * Link a "ComponentBinding/<Name>" node to data interface nodes to read from it.
	 * @param ComponentSource Name from ListComponentSources.
	 * @return Final name, made unique if needed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString AddComponentBinding(UOptimusDeformer* Deformer, const FString& BindingName, const FString& ComponentSource);

	/**
	 * The primary binding keeps its name.
	 * @return Final name, made unique if needed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API FString RenameComponentBinding(UOptimusDeformer* Deformer, const FString& BindingName, const FString& NewName);

	/**
	 * Changes the kind of component a binding reads from.
	 * @param ComponentSource Name from ListComponentSources.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void SetComponentBindingSource(UOptimusDeformer* Deformer, const FString& BindingName, const FString& ComponentSource);

	/** Removes a binding and every node reading it. The primary binding cannot be removed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API void RemoveComponentBinding(UOptimusDeformer* Deformer, const FString& BindingName);

	// Compilation

	/**
	 * Compiles the graphs and their shaders. Not undoable. Completes once shader compilation has finished.
	 * Raises if a previous Compile of the deformer has not completed yet.
	 * @return Await it from Python; over MCP, the tool call completes with it. Its Value holds the status and every graph and shader diagnostic.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Deformer Graph")
	UE_API UDeformerGraphCompileAsyncResult* Compile(UOptimusDeformer* Deformer);

private:
	/** Deformers whose Compile waits for shaders: another one would replace those shaders and mix the diagnostics of both. */
	TSet<TObjectKey<UOptimusDeformer>> CompilingDeformers;

	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};

#undef UE_API
