// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "MuCO/CustomizableObjectInstance.h"
#include "MuCO/CustomizableObjectParameterTypeDefinitions.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "Templates/SubclassOf.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "MuCOE/CustomizableObjectScriptingTypes.h"

#include "CustomizableObjectScriptingSubsystem.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

class UAnimInstance;
class UCustomizableObject;
class UCustomizableObjectInstance;
class UCustomizableObjectMacro;
class UCustomizableObjectMacroLibrary;
class UMaterialInterface;
class USkeletalMesh;
class USkeletalMeshComponent;
class UTexture;
namespace UE::Toolset { class FToolsetRegistration; }

// Functions are PythonCallable, callable as unreal.CustomizableObjectScriptingSubsystem, and AICallable: the subsystem is
// also the AI agent toolset (MCP), registered with the toolset registry when it is loaded, with tools dispatched on the
// subsystem instance. The registry converts arguments and results to and from JSON. mutable.ScriptingToolset.Enable turns the
// toolset off; Python can still call the functions.

/**
 * Creates, edits, inspects and compiles Customizable Objects and their graphs, and creates and edits Macro Libraries.
 *
 * A Customizable Object graph flows into its base Object node, which cannot be removed: component nodes link to its
 * Components pin. A child Customizable Object is attached to a Group node of its parent's graph.
 *
 * Workflow: GetGraphInfo, GetNodeTypeInfo for a node type's pins and property names, AddNode, SetNodeProperties, AddLink,
 * CompileCustomizableObject.
 * Use the recommended node types (ListNodeTypes with bOnlyRecommended), those the graph editor's context menu offers. Some
 * are one type with a property preset: a switch is a UCONodeSwitch with a PinType, a boolean AND or OR a UCONodeBoolLogicOp
 * with an Operation.
 *
 * The graph functions take a Customizable Object, or a macro of a Macro Library (GetMacro), whose graph they edit.
 *
 * Nodes and pins are addressed by name, as the functions return them:
 * - Node: the node's name, e.g. "CustomizableObjectNodeObject_0", not its title
 * - Pin:  "NodeName.PinName", e.g. "CustomizableObjectNodeObject_0.Components"; the pin's display name is also accepted.
 *         When a node has several pins of one direction with the same name, each is "NodeName.PinName#N", N counting from
 *         0 in the node's pin order; the unnumbered name is then rejected as ambiguous. Returned pin paths are numbered so.
 *         An input and an output pin can have the same path: functions taking a pin of either direction then need its Direction.
 * A pin's settings and editing options are in its node's PinDetails (FCustomizableObjectScriptingNodeInfo::PinDetails).
 *
 * Node types are node class names from ListNodeTypes, e.g. "UCustomizableObjectNodeFloatParameter".
 * Values are in Unreal text export format, e.g. "0.5", "(R=1,G=0,B=0,A=1)" or "/Game/Meshes/SKM_Body.SKM_Body".
 * A macro (a Macro Instance node's ParentMacro) is given and returned by its Name, in the node's ParentMacroLibrary.
 * Asset paths may be content browser virtual paths (e.g. "/All/Game/...").
 * The object's own settings (compile options...) are GetCustomizableObjectInfo's Properties, set with SetCustomizableObjectProperties.
 * UV layouts are read with GetLayoutInfo and GetLayoutUVInfo, and edited with SetLayoutProperties and the layout block functions.
 * As in the content browser, objects in folders the user cannot see are not found, read-only folders cannot be edited, and an
 * object cannot reference an asset the project's asset reference policy refuses (e.g. free content referencing paid content).
 *
 * Instances: CreateCustomizableObjectInstance, then GetCustomizableObjectInstanceInfo for its parameters and their values, the
 * typed Set...Parameter functions (SetFloatParameter, SetEnumParameter...), and UpdateCustomizableObjectInstance to generate
 * it. As with the instance's own functions, its object does not need to be compiled to set and read its values, which are not
 * checked against it: an update ignores, with a warning, a parameter the object does not have, a value of another type or an
 * unknown option, and the editor drops the values of parameters the object does not have when it compiles. Parameters without
 * a value read as the compiled object's defaults.
 *
 * CompileCustomizableObject, UpdateCustomizableObjectInstance and BakeCustomizableObjectInstance work in the background, so the
 * editor stays responsive: they return a result that completes once the work ends.
 *
 * BakeCustomizableObjectInstance turns an instance into regular assets (meshes, materials, textures), which it saves.
 *
 * Every change is one undo step. Errors raise, with a message starting with "[Code:Argument]". Assets are not saved, except
 * by BakeCustomizableObjectInstance.
 */
UCLASS(MinimalAPI)
class UCustomizableObjectScriptingSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	UE_API UCustomizableObjectScriptingSubsystem();
	UE_API virtual ~UCustomizableObjectScriptingSubsystem() override;

	//~ Begin UEditorSubsystem Interface
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	//~ End UEditorSubsystem Interface

	/** Registers or unregisters the class as a toolset. Python can call the functions either way. */
	UE_API void SetToolsetEnabled(bool bEnabled);

	//~ Begin IToolsetProvider Interface
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	UE_API virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End IToolsetProvider Interface

	// Assets

	/**
	 * Creates a Customizable Object asset, with a graph holding its base Object node.
	 * @param AssetPath Path of the new asset, e.g. "/Game/Characters/CO_Character".
	 * @param ParentObject Customizable Object the new one is a child of. Null or left out for a root object.
	 * @param ParentGroupNode Name, or group name, of a Group node of ParentObject's graph. Required if ParentObject is set.
	 * @param bMakeUniqueName If an asset exists at AssetPath, create the new one next to it with a free name, as the content browser
	 *                        makes it (e.g. "CO_Character1"), rather than fail.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API UCustomizableObject* CreateCustomizableObject(const FString& AssetPath, UCustomizableObject* ParentObject = nullptr, const FString& ParentGroupNode = TEXT(""), bool bMakeUniqueName = false);

	/**
	 * Deletes a Customizable Object asset. Refuses, listing them, while other assets reference it (e.g. a child object, an
	 * External Pin reading it or an instance), saved or not: unlike the content browser's Force Delete, it never clears them.
	 * @param AssetPath Path of the asset, e.g. "/Game/Characters/CO_Character". Virtual paths are accepted.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void DeleteCustomizableObject(const FString& AssetPath);

	/**
	 * Makes a Customizable Object a child of another one, attached to a Group node of the parent, or a root object again.
	 * @param Object The Customizable Object to attach to a parent, or to make a root object.
	 * @param ParentObject Null or left out to make Object a root object.
	 * @param ParentGroupNode Name, or group name, of a Group node of ParentObject's graph. Ignored if ParentObject is null.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetParentObject(UCustomizableObject* Object, UCustomizableObject* ParentObject = nullptr, const FString& ParentGroupNode = TEXT(""));

	/**
	 * Returns the parent of a Customizable Object, its own settings (Properties: compile options...) and, once it is
	 * compiled, its components, parameters (with their types, values and default values) and states with their runtime parameters and settings (mesh and texture
	 * streaming, live update mode, forced parameter values). States are set in the States property of the base Object node;
	 * without any, the object has one state, "Default".
	 * @param Object The Customizable Object to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingObjectInfo GetCustomizableObjectInfo(UCustomizableObject* Object);

	/**
	 * Sets settings of a Customizable Object itself, as listed in its info's Properties, as the Customizable Object editor's
	 * details panel and its Compile Options menu set them, as one undo step: e.g. compile options such as bUseLegacyLayouts,
	 * OptimizationLevel or TextureCompression, or MeshCompileType with the WorkingSet it uses. Root-only settings (most compile
	 * options) cannot be set on a child object, whose compilation uses its root's. Nothing is set if any setting cannot be.
	 * @param Object The Customizable Object to edit.
	 * @param Properties Setting name to value, in the format of SetNodeProperties, e.g. MeshCompileType "Full".
	 * @return The object info, with its updated settings.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingObjectInfo SetCustomizableObjectProperties(UCustomizableObject* Object, const TMap<FString, FString>& Properties);

	/**
	 * Compiles a Customizable Object in the background, so the editor stays responsive. Compile the root object to validate
	 * the whole hierarchy. Edits made while it compiles may not be included in the result. In a commandlet it compiles before
	 * returning.
	 * @param Object The Customizable Object to compile.
	 * @param bGatherReferences Gather the asset references the object uses. Modifies the object. False by default.
	 * @return A result that completes with the compiler's errors and warnings, or with the error if the object cannot be compiled.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API UCustomizableObjectScriptingCompileAsyncResult* CompileCustomizableObject(UCustomizableObject* Object, bool bGatherReferences = false);

	// Macro Libraries

	/**
	 * Creates a Macro Library asset holding one macro, with an empty graph and no inputs or outputs.
	 * @param AssetPath Path of the new asset, e.g. "/Game/Macros/ML_Body".
	 * @param MacroName Name of its macro.
	 * @param bMakeUniqueName If an asset exists at AssetPath, create the new one next to it with a free name, as for
	 *                        CreateCustomizableObject, rather than fail.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API UCustomizableObjectMacroLibrary* CreateMacroLibrary(const FString& AssetPath, const FString& MacroName, bool bMakeUniqueName = false);

	/**
	 * Returns the macros of a Macro Library, with their inputs and outputs.
	 * @param MacroLibrary The Macro Library to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingMacroLibraryInfo GetMacroLibraryInfo(UCustomizableObjectMacroLibrary* MacroLibrary);

	/**
	 * Returns a macro of a Macro Library, to pass to the graph functions to edit its graph, as a Customizable Object is passed.
	 * @param MacroLibrary The Macro Library to read.
	 * @param MacroName Name of the macro.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API UCustomizableObjectMacro* GetMacro(UCustomizableObjectMacroLibrary* MacroLibrary, const FString& MacroName);

	/**
	 * Adds a macro to a Macro Library, with an empty graph and no inputs or outputs, as one undo step.
	 * @param MacroLibrary The Macro Library to edit.
	 * @param MacroName Name of the new macro, unique as FCustomizableObjectScriptingMacroInfo::Name states.
	 * @return The macro.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingMacroInfo AddMacro(UCustomizableObjectMacroLibrary* MacroLibrary, const FString& MacroName);

	/**
	 * Removes a macro from a Macro Library, as one undo step. Closes the library's open editors. Macro Instance nodes using it
	 * are left without a macro, as when the Macro Library editor removes it.
	 * @param MacroLibrary The Macro Library to edit.
	 * @param MacroName Name of the macro.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void RemoveMacro(UCustomizableObjectMacroLibrary* MacroLibrary, const FString& MacroName);

	/**
	 * Sets settings of a macro, as one undo step. Nothing is set if any setting cannot be.
	 * @param MacroLibrary The Macro Library to edit.
	 * @param MacroName Name of the macro.
	 * @param Properties Setting to value: "Name" (as for AddMacro) or "Description".
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetMacroProperties(UCustomizableObjectMacroLibrary* MacroLibrary, const FString& MacroName, const TMap<FString, FString>& Properties);

	/**
	 * Adds an input or an output to a macro, as one undo step.
	 * Macro Instance nodes get its pin once refreshed: see SetMacroVariableProperties.
	 * @param MacroLibrary The Macro Library to edit.
	 * @param MacroName Name of the macro.
	 * @param VariableName Name of the new variable, unique as FCustomizableObjectScriptingMacroVariableInfo::Name states.
	 * @param Direction "Input" or "Output".
	 * @param PinType Pin type, e.g. "mesh": one of those the Macro Library editor offers for a variable.
	 * @return The variable.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingMacroVariableInfo AddMacroVariable(UCustomizableObjectMacroLibrary* MacroLibrary, const FString& MacroName, const FString& VariableName, const FString& Direction, FName PinType);

	/**
	 * Removes an input or an output of a macro, as one undo step. The links of its pins in the macro's graph and in its loaded
	 * Macro Instance nodes are removed.
	 * @param MacroLibrary The Macro Library to edit.
	 * @param MacroName Name of the macro.
	 * @param VariableName Name of the variable.
	 * @param Direction "Input" or "Output". Can be left empty unless the macro has an input and an output with that name.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void RemoveMacroVariable(UCustomizableObjectMacroLibrary* MacroLibrary, const FString& MacroName, const FString& VariableName, const FString& Direction = TEXT(""));

	/**
	 * Sets settings of an input or an output of a macro, as one undo step. Nothing is set if any setting cannot be.
	 * Macro Instance nodes keep their pins until refreshed, as with the Macro Library editor: compiling an object reports
	 * those it uses, and SetNodeProperties refreshes one (e.g. setting its ParentMacro to the same macro). The pin of a
	 * renamed variable keeps its links; that of a retyped one becomes an orphaned pin with them (see
	 * FCustomizableObjectScriptingPinDetails::bIsOrphaned).
	 * @param MacroLibrary The Macro Library to edit.
	 * @param MacroName Name of the macro.
	 * @param VariableName Name of the variable.
	 * @param Properties Setting to value: "Name" or "PinType", as for AddMacroVariable.
	 * @param Direction "Input" or "Output". Can be left empty unless the macro has an input and an output with that name.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetMacroVariableProperties(UCustomizableObjectMacroLibrary* MacroLibrary, const FString& MacroName, const FString& VariableName, const TMap<FString, FString>& Properties, const FString& Direction = TEXT(""));

	// Discovery

	/**
	 * Lists the node types that can be added, without their pins and properties (see GetNodeTypeInfo).
	 * @param Filter Case-insensitive text matched against the type, display name and category. Empty lists everything.
	 * @param bOnlyRecommended Only list the node types recommended for new graphs: those the graph editor's context menu offers
	 *                         that are neither experimental nor deprecated (the menu shows those too, with a badge). Others are
	 *                         legacy types kept to load old graphs, or nodes the editor creates itself. Some menu entries are one
	 *                         type with a property preset, e.g. UCONodeSwitch with a PinType.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TArray<FCustomizableObjectScriptingNodeTypeInfo> ListNodeTypes(const FString& Filter, bool bOnlyRecommended);

	/**
	 * Returns a node type with the pins and settable properties of a new node of that type.
	 * @param NodeType Node type from ListNodeTypes, e.g. "UCustomizableObjectNodeFloatParameter".
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeTypeInfo GetNodeTypeInfo(const FString& NodeType);

	// Graph

	/**
	 * Returns the nodes of the graph of a Customizable Object or macro, with their pins, and its links.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingGraphInfo GetGraphInfo(UObject* ObjectOrMacro);

	// Nodes

	/**
	 * Returns a node with its pins, their links, and its settable properties.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to read.
	 * @param NodeName Name of a node of the graph, as GetGraphInfo returns it (e.g. "CustomizableObjectNodeFloatParameter_0"), not its title.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeInfo GetNodeInfo(UObject* ObjectOrMacro, const FString& NodeName);

	/**
	 * Adds a node.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeType Node type from ListNodeTypes, e.g. "UCustomizableObjectNodeFloatParameter". A graph has one base
	 *                 Object node (UCustomizableObjectNodeObject): another one is refused. An external node needs the operation
	 *                 or type it stands for, e.g. a UCONodeExternalTypeParameter's DefaultValue.
	 * @param Properties Property name to value, set before the node builds its pins (e.g. a switch's pin type), as the
	 *                   graph editor's context menu does. Nothing is added if any property cannot be set.
	 *                   A value cannot reference an object private to another package (e.g. a subobject of another
	 *                   Customizable Object), as the object could not be saved then, nor an asset the project's asset
	 *                   reference policy does not let its asset reference, as the editor's asset pickers would not offer it.
	 * @param Position Graph editor position, layout only.
	 * @return The node, with its pins and properties.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeInfo AddNode(UObject* ObjectOrMacro, const FString& NodeType, const TMap<FString, FString>& Properties, FVector2D Position);

	/**
	 * Sets properties of a node, as listed in its Properties, as one undo step. The node updates as when the details
	 * panel edits them, then rebuilds its pins from them, keeping its links where the pins remain. Values are set in the
	 * order the node type declares its properties, and each one keeps the value given, even if setting a later one changes
	 * it (e.g. a projector's ProjectorBone resets its DefaultValue). Nothing is set if any property cannot be.
	 * Also sets the settings of a comment box: NodeWidth, NodeHeight (at least 1), CommentColor, FontSize (1 to 1000),
	 * bCommentBubbleVisible_InDetailsPanel ("Show Bubble When Zoomed"), bColorCommentBubble ("Color Bubble"), MoveMode
	 * (GroupMovement moves the nodes inside the box with it, NoGroupMovement does not) and NodeDetails (its tooltip).
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeName Name of a node or comment box of the graph, as GetGraphInfo returns it.
	 * @param Properties Property name to value. A partial struct value (e.g. "(R=1)") only sets the fields it lists.
	 *                   A value cannot reference an object private to another package, as for AddNode.
	 * @return The node, with its updated pins.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeInfo SetNodeProperties(UObject* ObjectOrMacro, const FString& NodeName, const TMap<FString, FString>& Properties);

	/**
	 * Moves a node in the graph editor.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeName Name of a node or comment box of the graph, as GetGraphInfo returns it.
	 * @param Position Graph editor position, layout only.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetNodePosition(UObject* ObjectOrMacro, const FString& NodeName, FVector2D Position);

	/**
	 * Sets the comment of a node: the text of a comment box, or the comment bubble shown above any other node.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeName Name of a node or comment box of the graph, as GetGraphInfo returns it.
	 * @param Comment An empty comment removes the bubble.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetNodeComment(UObject* ObjectOrMacro, const FString& NodeName, const FString& Comment);

	/**
	 * Adds a comment box: a frame with a title, to group and describe the nodes inside it. It has no pins. Its other
	 * settings (font size, bubble, move mode...) start as the graph editor's preferences set them; read them in its
	 * Properties and change them, or its size and color, with SetNodeProperties. Move it with SetNodePosition, retitle it
	 * with SetNodeComment, remove it with RemoveNodes.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param Comment Title of the box.
	 * @param Position Graph editor position of its top left corner, layout only. To frame nodes, start about 50 above and
	 *                 to the left of them.
	 * @param Size Width and height, at least 1. The graph editor makes 400 x 100 boxes.
	 * @param Color The graph editor's default is white: (R=1,G=1,B=1,A=1).
	 * @return The comment box, with its properties.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeInfo AddComment(UObject* ObjectOrMacro, const FString& Comment, FVector2D Position, FVector2D Size, FLinearColor Color);

	/**
	 * Removes nodes and comment boxes, and their links, as the graph editor's Delete command does, as one undo step. Nothing
	 * is removed if any node is not found or cannot be removed (bCanDelete false, e.g. the base Object node).
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeNames Names of nodes or comment boxes of the graph, as GetGraphInfo returns them.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void RemoveNodes(UObject* ObjectOrMacro, const TArray<FString>& NodeNames);

	// Pins

	/**
	 * Adds a pin to a node that has an "Add pin" button in the graph editor (bCanAddPin), as pressing it does: e.g. a LOD
	 * input of a Skeletal Mesh Make node, or a morph input of a Mesh Morph Stack Definition node.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeName Name of a node of the graph with bCanAddPin.
	 * @return The pins added.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API TArray<FCustomizableObjectScriptingPinInfo> AddPin(UObject* ObjectOrMacro, const FString& NodeName);

	/**
	 * Removes a pin the node allows to remove (bCanRemove), as the graph editor's "Remove pin" menu entry does: usually a
	 * pin added with AddPin. Some nodes keep at least one such pin, or refuse to remove a linked pin: remove the link first.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param PinPath Path of an input or output pin.
	 * @param Direction "Input" or "Output". Required when the node has an input and an output pin of that name, which is
	 *                  rejected as ambiguous otherwise; empty to find the pin in either direction.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void RemovePin(UObject* ObjectOrMacro, const FString& PinPath, const FString& Direction = TEXT(""));

	/**
	 * Sets the name typed in a pin's name box in the graph editor (EditableName), for pins that have one (bCanRename): e.g.
	 * the morph a Mesh Morph Stack Definition input applies. Its pin path does not change.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param PinPath Path of an input or output pin.
	 * @param Name The name to type in the pin's name box.
	 * @param Direction "Input" or "Output". Required when the node has an input and an output pin of that name, which is
	 *                  rejected as ambiguous otherwise; empty to find the pin in either direction.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetPinName(UObject* ObjectOrMacro, const FString& PinPath, const FString& Name, const FString& Direction = TEXT(""));

	/**
	 * Sets settings of a pin, as listed in its Properties (in its node's PinDetails), as the node's Pin Viewer edits them, as
	 * one undo step: e.g. the PinMode of a Mesh Section's texture pin ("Mutable" when Mutable must modify the texture, as
	 * images projected or added by modifiers need), its UVLayoutMode or its ReferenceTexture. Some settings cannot change
	 * while the pin is linked (e.g. PinMode): set them before linking. The node may rebuild its pins. Nothing is set if any setting cannot be.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param PinPath Path of an input or output pin of the graph: "NodeName.PinName".
	 * @param Properties Setting name to value, in the format of SetNodeProperties.
	 * @param Direction "Input" or "Output", as for SetPinName.
	 * @return The node, with its rebuilt pins.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeInfo SetPinProperties(UObject* ObjectOrMacro, const FString& PinPath, const TMap<FString, FString>& Properties, const FString& Direction = TEXT(""));

	/**
	 * Changes the type or subtype of a pin, as the "Pin Type" and "Pin Subtype" entries of the pin's context menu in the graph
	 * editor do, for pins with AllowedPinTypes or AllowedPinSubTypes: e.g. a parameter pin of a Material Modify node (Float, Color,
	 * Texture or Passthrough Texture), a layer pin of a Texture Layer node, or a material slot pin of a Skeletal Mesh Component
	 * node (Overlay or Override). As in the graph editor, a linked pin cannot change its type, but can change its subtype. The
	 * node rebuilds its pins, as one undo step: the pin may get other settings and another path. Nothing is set if any value
	 * cannot be.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param PinPath Path of an input or output pin of the graph: "NodeName.PinName".
	 * @param PinType One of the pin's AllowedPinTypes, or None to keep its type.
	 * @param PinSubType One of the pin's AllowedPinSubTypes, or None to keep its subtype. Checked against the pin before its
	 *                   type changes.
	 * @param Direction "Input" or "Output", as for SetPinName.
	 * @return The node, with its rebuilt pins.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeInfo SetPinType(UObject* ObjectOrMacro, const FString& PinPath, FName PinType, FName PinSubType = NAME_None, const FString& Direction = TEXT(""));

	/**
	 * Hides or shows a pin, as the visibility box of the node's Pin Viewer does. Only unlinked pins of nodes with a Pin
	 * Viewer can be hidden, and some nodes keep some pins visible; any pin can be shown.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param PinPath Path of an input or output pin of the graph: "NodeName.PinName".
	 * @param bHidden True to hide the pin, false to show it.
	 * @param Direction "Input" or "Output", as for SetPinName.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetPinHidden(UObject* ObjectOrMacro, const FString& PinPath, bool bHidden, const FString& Direction = TEXT(""));

	/**
	 * Sets settings of a UV layout (its Properties), as its layout editor does, as one undo step: a mesh pin's layout, or a
	 * node's own (e.g. the blocks an Edit Mesh Section patches; none on a new node). A new mesh pin layout is 4x4 with one
	 * block covering it. Grid sizes are powers of two up to 128; with the Fixed PackingStrategy, GridSize is at most
	 * MaxGridSize. A new GridSize scales the blocks to keep covering the same UVs; one that would make two blocks without a
	 * mask overlap that did not before is refused, as only the first would get the vertices of the shared cells. Blocks are
	 * edited with the block functions. Nothing is set if any setting cannot be.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeNameOrPinPath The node, for its own layouts, or the path of a mesh pin.
	 * @param LayoutIndex From 0 to the node's or the pin's NumLayouts - 1.
	 * @param Properties Setting name to value, as for SetNodeProperties, e.g. GridSize "(X=8,Y=8)".
	 * @param Direction "Input" or "Output", for a pin path, as for SetPinName.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetLayoutProperties(UObject* ObjectOrMacro, const FString& NodeNameOrPinPath, int32 LayoutIndex, const TMap<FString, FString>& Properties, const FString& Direction = TEXT(""));

	/**
	 * Returns a UV layout: its settings and its blocks, with the Ids the block functions take.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to read.
	 * @param NodeNameOrPinPath The node or the mesh pin, as for SetLayoutProperties.
	 * @param LayoutIndex From 0 to the node's or the pin's NumLayouts - 1.
	 * @param Direction "Input" or "Output", for a pin path, as for SetPinName.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingLayoutInfo GetLayoutInfo(UObject* ObjectOrMacro, const FString& NodeNameOrPinPath, int32 LayoutIndex, const FString& Direction = TEXT(""));

	/**
	 * Returns what a UV layout's layout editor shows of its mesh: the grid cells its UVs fall in, those no block covers, and
	 * the automatic blocks. Loads the mesh if needed.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to read.
	 * @param NodeNameOrPinPath The node or the mesh pin, as for SetLayoutProperties.
	 * @param LayoutIndex From 0 to the node's or the pin's NumLayouts - 1.
	 * @param Direction "Input" or "Output", for a pin path, as for SetPinName.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingLayoutUVInfo GetLayoutUVInfo(UObject* ObjectOrMacro, const FString& NodeNameOrPinPath, int32 LayoutIndex, const FString& Direction = TEXT(""));

	/**
	 * Adds the automatic blocks (GetLayoutUVInfo's AutomaticBlocks) to a UV layout's blocks, as the layout editor's Consolidate
	 * Blocks does, as one undo step, so that they can be edited. Compiling makes them anyway. Every block gets a new Id. Needs
	 * a mesh (a modifier's layout has none), the Rectangles AutomaticBlocksStrategy and a PackingStrategy other than Overlay.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeNameOrPinPath The node or the mesh pin, as for SetLayoutProperties.
	 * @param LayoutIndex From 0 to the node's or the pin's NumLayouts - 1.
	 * @param Direction "Input" or "Output", for a pin path, as for SetPinName.
	 * @return The layout's blocks, the added ones last.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API TArray<FCustomizableObjectScriptingLayoutBlockInfo> AddAutomaticLayoutBlocks(UObject* ObjectOrMacro, const FString& NodeNameOrPinPath, int32 LayoutIndex, const FString& Direction = TEXT(""));

	/**
	 * Adds a block to a UV layout, with a new Id, as the layout editor's Add Block does, as one undo step. Not for an Overlay
	 * layout. Nothing is added if any value cannot be set.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeNameOrPinPath The node or the mesh pin, as for SetLayoutProperties.
	 * @param LayoutIndex From 0 to the node's or the pin's NumLayouts - 1.
	 * @param Min Top left cell.
	 * @param Max Bottom right corner, excluded: Min (0,0) and Max (2,1) is two cells.
	 * @param Properties Its other fields, as for SetLayoutBlockProperties, e.g. Priority "1". Empty for the defaults.
	 * @param Direction "Input" or "Output", for a pin path, as for SetPinName.
	 * @return The new block.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingLayoutBlockInfo AddLayoutBlock(UObject* ObjectOrMacro, const FString& NodeNameOrPinPath, int32 LayoutIndex, FIntPoint Min, FIntPoint Max, const TMap<FString, FString>& Properties, const FString& Direction = TEXT(""));

	/**
	 * Removes blocks of a UV layout, as the layout editor's Delete does, as one undo step. Not for an Overlay layout. Nothing
	 * is removed if any block is not found.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeNameOrPinPath The node or the mesh pin, as for SetLayoutProperties.
	 * @param LayoutIndex From 0 to the node's or the pin's NumLayouts - 1.
	 * @param BlockIds The Ids of the blocks.
	 * @param Direction "Input" or "Output", for a pin path, as for SetPinName.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void RemoveLayoutBlocks(UObject* ObjectOrMacro, const FString& NodeNameOrPinPath, int32 LayoutIndex, const TArray<FString>& BlockIds, const FString& Direction = TEXT(""));

	/**
	 * Sets the same field values on blocks of a UV layout, as the layout editor does on the selected blocks, as one undo step,
	 * keeping their Ids. A value can give only some fields: e.g. Max "(X=2)" keeps each block's Max.Y. Not for an Overlay
	 * layout. Nothing is set if any block is not found or any value cannot be set.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeNameOrPinPath The node or the mesh pin, as for SetLayoutProperties.
	 * @param LayoutIndex From 0 to the node's or the pin's NumLayouts - 1.
	 * @param BlockIds The Ids of the blocks.
	 * @param Properties Field name to value (the block's Properties), e.g. Max "(X=4,Y=2)" or Priority "1".
	 * @param Direction "Input" or "Output", for a pin path, as for SetPinName.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetLayoutBlockProperties(UObject* ObjectOrMacro, const FString& NodeNameOrPinPath, int32 LayoutIndex, const TArray<FString>& BlockIds, const TMap<FString, FString>& Properties, const FString& Direction = TEXT(""));

	/**
	 * Sets the Expose Pin node an External Pin node takes its value from, as its details panel does: the External Pin's
	 * output then carries what is linked to the Expose Pin's input, in the same or another object. Both nodes must have the
	 * same PinType. The node info of an External Pin reports its current source.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param NodeName An External Pin node (UCustomizableObjectNodeExternalPin) of the graph.
	 * @param SourceObject The object of the Expose Pin node; it can be the edited object.
	 * @param ExposePinNodeName An Expose Pin node (UCustomizableObjectNodeExposePin) of SourceObject. Empty to only set the
	 *                          object, without an Expose Pin, as choosing the object in the details panel does.
	 * @return The External Pin node.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingNodeInfo SetExternalPinSource(UObject* ObjectOrMacro, const FString& NodeName, UCustomizableObject* SourceObject, const FString& ExposePinNodeName);

	// Links

	/**
	 * Links an output pin to an input pin, as the graph editor does. An input pin that is not an array loses its previous link.
	 * A hidden pin (e.g. a material parameter of a Mesh Section node, hidden until used) is shown, as a linked pin cannot be hidden.
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param OutputPinPath Path of an output pin of the graph: "NodeName.PinName".
	 * @param InputPinPath Path of an input pin of the graph: "NodeName.PinName".
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void AddLink(UObject* ObjectOrMacro, const FString& OutputPinPath, const FString& InputPinPath);

	/**
	 * Removes the link between an output pin and an input pin, also of an orphaned pin (see PinDetails' bIsOrphaned).
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param OutputPinPath Path of the linked output pin: "NodeName.PinName".
	 * @param InputPinPath Path of the linked input pin: "NodeName.PinName".
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void RemoveLink(UObject* ObjectOrMacro, const FString& OutputPinPath, const FString& InputPinPath);

	/**
	 * Removes every link of a pin, as the graph editor's "Break All Pin Links" menu entry does, also of an orphaned pin (see
	 * PinDetails' bIsOrphaned).
	 * @param ObjectOrMacro The Customizable Object, or macro (GetMacro), whose graph to edit.
	 * @param PinPath Path of an input or output pin of the graph: "NodeName.PinName".
	 * @param Direction "Input" or "Output", as for SetPinName.
	 * @return Number of links removed; 0 if the pin had none.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API int32 RemoveAllLinks(UObject* ObjectOrMacro, const FString& PinPath, const FString& Direction = TEXT(""));

	// Instances

	/**
	 * Creates a Customizable Object instance asset, as the Customizable Object's "Create New Instance" menu entry does.
	 * @param AssetPath Path of the new asset, e.g. "/Game/Characters/CO_Character_Inst".
	 * @param Object The Customizable Object the instance is of. It does not need to be compiled.
	 * @param bMakeUniqueName If an asset exists at AssetPath, create the new one next to it with a free name, as for CreateCustomizableObject.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API UCustomizableObjectInstance* CreateCustomizableObjectInstance(const FString& AssetPath, UCustomizableObject* Object, bool bMakeUniqueName = false);

	/**
	 * Deletes a Customizable Object instance asset. Refuses, listing them, while other assets reference it, as DeleteCustomizableObject does.
	 * @param AssetPath Path of the asset, e.g. "/Game/Characters/CO_Character_Inst". Virtual paths are accepted.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void DeleteCustomizableObjectInstance(const FString& AssetPath);

	/**
	 * Makes an instance an instance of another Customizable Object. The values of the parameters the objects share are kept;
	 * if the new object is compiled, those of parameters it does not have are dropped, as one undo step.
	 * As the instance's own SetObject, an update of the instance already running or queued is not cancelled: what it generates
	 * for the previous object is set on the instance when it ends, until the instance is updated again.
	 * @param Instance The instance to edit.
	 * @param Object The Customizable Object the instance is to be of.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetInstanceCustomizableObject(UCustomizableObjectInstance* Instance, UCustomizableObject* Object);

	/**
	 * Returns the object of an instance, its current state and its parameters with their values: every parameter of
	 * its compiled object, or, before the object is compiled, the values the instance set. Their types, values and defaults are the
	 * compiled object's: see GetCustomizableObjectInfo. Which parameters have an effect is known once the instance is updated:
	 * see the result of UpdateCustomizableObjectInstance.
	 * @param Instance The instance to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API FCustomizableObjectScriptingInstanceInfo GetCustomizableObjectInstanceInfo(UCustomizableObjectInstance* Instance);

	/**
	 * Sets the state of an instance, as the instance editor's state selector does, as one undo step.
	 * @param Instance The instance to edit.
	 * @param State A state of the instance's object, as GetCustomizableObjectInfo lists them. Not checked: an update ignores an unknown one.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetInstanceState(UCustomizableObjectInstance* Instance, const FString& State);

	/**
	 * Sets parameters of an instance back to their object's defaults, as the instance editor's reset buttons do, as one undo
	 * step. A parameter without a value is ignored.
	 * @param Instance The instance to edit.
	 * @param ParameterNames Parameters to reset. Empty resets all of them.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void ResetInstanceParameters(UCustomizableObjectInstance* Instance, const TArray<FString>& ParameterNames);

	/**
	 * Sets random values to the Float (between 0 and 1, whatever the parameter's range), Bool, enum and Color parameters of an
	 * instance, as one undo step. Others keep their values. Its object must be compiled: the values are drawn for its parameters.
	 * @param Instance The instance to edit.
	 * @param Seed The same seed gives the same values for the same compiled object.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void RandomizeInstanceParameters(UCustomizableObjectInstance* Instance, int32 Seed);

	/**
	 * Generates the meshes, materials and textures of an instance from its parameters, in the background. If its object is not
	 * compiled, the update compiles it first, as any update does (the editor's automatic compilation), unless that is disabled
	 * or the object's last compilation failed: the result is then an Error (see CompileCustomizableObject). In a commandlet it
	 * compiles and updates before returning.
	 * The functions that change an instance (Set...Parameter, SetInstanceState, ResetInstanceParameters...) do not update it: set
	 * all the values, then call this once to get what the instance generates. With nothing to regenerate, it completes with
	 * what the instance generated, once no other update of it is pending.
	 * What is generated is transient: it is not saved with the instance.
	 * @param Instance The instance to update.
	 * @return A result that completes with the update's result, the components it generated (their meshes and materials) and
	 *         the parameters that had an effect, or with the error if the instance cannot be updated.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API UCustomizableObjectScriptingInstanceUpdateAsyncResult* UpdateCustomizableObjectInstance(UCustomizableObjectInstance* Instance);

	/**
	 * Applies what an instance generated for one of its components to a skeletal mesh component, as one undo step, as the
	 * instance's update does on the components it is used by: the mesh, override materials, overlay materials, and the anim
	 * class and physics asset when the object manages them. Each is set to the generated value, or cleared when the instance
	 * generated none, overriding what other code set. For a component the instance does not drive itself (e.g. one a script
	 * spawned). The instance must have been updated first.
	 * @param Instance The instance to read.
	 * @param ComponentName A component the instance generated, as UpdateCustomizableObjectInstance's result lists them.
	 * @param Component The skeletal mesh component to set.
	 * @return Whether anything on the component changed. False if it raises.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API bool ApplyInstanceToSkeletalMeshComponent(UCustomizableObjectInstance* Instance, const FString& ComponentName, USkeletalMeshComponent* Component);

	/**
	 * Returns all the parameter values of an instance and its state as text, as the instance editor's "Copy All Parameters"
	 * copies them but without the instance's object or the parameters' Ids, which belong to one compilation of the object,
	 * and with the values in parameter name order: the same values always give the same text. Set them back, or on another
	 * instance, with ImportInstanceParameters.
	 * Only the values the instance set are listed: "()" for an instance at its defaults.
	 * @param Instance The instance to read.
	 * @return No value if it raises.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<FString> ExportInstanceParameters(UCustomizableObjectInstance* Instance);

	/**
	 * Sets all the parameter values of an instance from text that ExportInstanceParameters returned, or that the instance
	 * editor's "Copy All Parameters" copied, as one undo step. The text is all the values: the
	 * parameters it does not list are reset to their defaults, as is the state if it names none. Values are set by name, also
	 * from an instance of another object; those of parameters the instance's object does not have are dropped. The instance
	 * keeps its object, also when the text names one. With a compiled object, an option it does not have becomes the default,
	 * as when the editor loads the instance; without one, the values are kept as given until it compiles.
	 * Nothing is set if the text cannot be read, or has a value a Set...Parameter function would refuse: an asset the instance
	 * could not reference, or a Primitive value that is not a primitive.
	 * @param Instance The instance to edit.
	 * @param Parameters The text.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void ImportInstanceParameters(UCustomizableObjectInstance* Instance, const FString& Parameters);

	// Instance baking

	/**
	 * Bakes an instance into regular assets (skeletal meshes, materials, textures...), as the Customizable Object editor's "Bake
	 * Instance" does, in the background. The bake compiles the object with high quality textures and updates a copy of the
	 * instance first, which can take a while. Not available in a commandlet, where nothing ticks the bake.
	 * Unlike other functions, it saves the assets it bakes, without asking, overwriting assets of the same name in OutputPath.
	 * The baked assets reference the resources they do not bake (unless bExportAllResources), without the asset reference
	 * policy checks that functions setting a reference apply.
	 * Only one instance bakes at a time: while another one bakes, this raises, and while the editor's "Bake Instance" bakes one,
	 * the bake fails (its result's bSucceeded is false).
	 * @param Instance The instance to bake. The asset is not modified, but if the bake recompiles its object (for high quality
	 *                 textures), the object's instances lose what they generated and must be updated again.
	 * @param OutputPath Folder of the baked assets, e.g. "/Game/Baked". Virtual paths are accepted.
	 * @param BaseName Name part of every baked asset, e.g. "Character" for "SK_Character_Body". Empty for the instance's name.
	 *                 Without characters file names cannot have (e.g. ":" or "/").
	 * @param bExportAllResources Also bake the resources the instance uses unmodified (e.g. a texture Mutable passes through),
	 *                            rather than referencing them.
	 * @param bGenerateConstantMaterialInstances Bake Material Instance Constants rather than the instance's material instances.
	 * @return A result that completes with whether the bake succeeded and the assets it saved, or with the error if the bake
	 *         cannot start.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API UCustomizableObjectScriptingInstanceBakeAsyncResult* BakeCustomizableObjectInstance(UCustomizableObjectInstance* Instance, const FString& OutputPath, const FString& BaseName = TEXT(""),
		bool bExportAllResources = false, bool bGenerateConstantMaterialInstances = false);

	// Instance parameters
	//
	// Each type has a setter and a getter, as the instance's own: a setter does not check the parameter and the value against its
	// object (see the class comment). A getter returns the value set, or the compiled object's default; without either it raises
	// NotFound, as for a parameter of another type. A getter returns no value (None, or null over the toolset) when it raises:
	// an object parameter's getter returns a null value set for a parameter set to no asset. A setter is one undo step, and
	// does not update the instance: see UpdateCustomizableObjectInstance. An asset value, or an asset a
	// struct value references, cannot be one the project's asset reference policy does not let the instance reference, nor in a
	// folder the user cannot see; null sets no asset, rather than the object's default (see ResetInstanceParameters).

	/**
	 * Sets the value of a Bool parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Bool parameter.
	 * @param Value The value.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetBoolParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, bool Value);

	/**
	 * Returns the value of a Bool parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Bool parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<bool> GetBoolParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Enum parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName An Enum parameter.
	 * @param Value One of the parameter's EnumValues. An update uses the default for another one.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetEnumParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, const FString& Value);

	/**
	 * Returns the value of a Enum parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName An Enum parameter.
	 * @return The selected option.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<FString> GetEnumParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Float parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Float parameter.
	 * @param Value The value.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetFloatParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, float Value);

	/**
	 * Returns the value of a Float parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Float parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<float> GetFloatParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Color parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Color parameter.
	 * @param Value The value.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetColorParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, FLinearColor Value);

	/**
	 * Returns the value of a Color parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Color parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<FLinearColor> GetColorParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Transform parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Transform parameter.
	 * @param Value The value.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetTransformParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, const FTransform& Value);

	/**
	 * Returns the value of a Transform parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Transform parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<FTransform> GetTransformParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Projector parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Projector parameter.
	 * @param Value Position, direction, up vector, scale and angle of the projector. An update always uses the compiled
	 *              parameter's ProjectionType.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetProjectorParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, const FCustomizableObjectProjector& Value);

	/**
	 * Returns the value of a Projector parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Projector parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<FCustomizableObjectProjector> GetProjectorParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Texture parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Texture parameter.
	 * @param Value The asset, or null for none. For the object's default instead, see ResetInstanceParameters.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetTextureParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, UTexture* Value = nullptr);

	/**
	 * Returns the value of a Texture parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Texture parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<UTexture*> GetTextureParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Skeletal Mesh parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A SkeletalMesh parameter.
	 * @param Value The asset, or null for none. For the object's default instead, see ResetInstanceParameters.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetSkeletalMeshParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, USkeletalMesh* Value = nullptr);

	/**
	 * Returns the value of a Skeletal Mesh parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A SkeletalMesh parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<USkeletalMesh*> GetSkeletalMeshParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Material parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Material parameter.
	 * @param Value The asset, or null for none. For the object's default instead, see ResetInstanceParameters.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetMaterialParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, UMaterialInterface* Value = nullptr);

	/**
	 * Returns the value of a Material parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Material parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<UMaterialInterface*> GetMaterialParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Anim Class parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName An AnimClass parameter.
	 * @param Value An Animation Blueprint's generated class, or null for none. For the object's default instead, see
	 *              ResetInstanceParameters.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetAnimClassParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, TSubclassOf<UAnimInstance> Value = nullptr);

	/**
	 * Returns the value of a Anim Class parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName An AnimClass parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<TSubclassOf<UAnimInstance>> GetAnimClassParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a InstancedStruct parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName An InstancedStruct parameter (an external type).
	 * @param Value A struct of the parameter's struct type, or of a type derived from it, as its DefaultValue shows it. An
	 *              update ignores another one. Not empty.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetInstancedStructParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, const FInstancedStruct& Value);

	/**
	 * Returns the value of a InstancedStruct parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName An InstancedStruct parameter (an external type).
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<FInstancedStruct> GetInstancedStructParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

	/**
	 * Sets the value of a Primitive parameter of an instance, as one undo step.
	 * @param Instance The instance to edit.
	 * @param ParameterName A Primitive parameter.
	 * @param Value A primitive, e.g. an FCustomizableObjectPlane; an FCustomizableObjectEmptyPrimitive for none.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Mutable")
	UE_API void SetPrimitiveParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName, const TInstancedStruct<FCustomizableObjectPrimitive>& Value);

	/**
	 * Returns the value of a Primitive parameter of an instance, or no value if it raises.
	 * @param Instance The instance to read.
	 * @param ParameterName A Primitive parameter.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Mutable")
	UE_API TOptional<TInstancedStruct<FCustomizableObjectPrimitive>> GetPrimitiveParameter(UCustomizableObjectInstance* Instance, const FString& ParameterName);

private:
	/** Makes a change to an instance as one undo step. Does not update it. */
	void ApplyInstanceChange(UCustomizableObjectInstance* Instance, const FText& Description, TFunctionRef<void()> Change);

	/** Bound to FBakingConfiguration::OnBakeOperationCompletedCallback by BakeCustomizableObjectInstance. Not callable from scripts. */
	UFUNCTION()
	void OnBakeOperationCompleted(const FCustomizableObjectInstanceBakeOutput BakeOperationOutput);

	/** The result of the bake BakeCustomizableObjectInstance started, until it completes. Only one instance bakes at a time. */
	UPROPERTY(Transient)
	TObjectPtr<UCustomizableObjectScriptingInstanceBakeAsyncResult> BakeAsyncResult;

	/** The instance being baked, while BakeAsyncResult is set. */
	TWeakObjectPtr<UCustomizableObjectInstance> BakingInstance;

	/** While set, registers the class as a toolset whenever the toolset registry is loaded. */
	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};

#undef UE_API
