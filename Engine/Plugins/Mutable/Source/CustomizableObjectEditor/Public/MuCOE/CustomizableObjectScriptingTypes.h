// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/IntPoint.h"
#include "Math/Vector2D.h"
#include "Misc/Guid.h"
#include "MuCO/CustomizableObjectInstance.h"
#include "UObject/ObjectPtr.h"

#include "CustomizableObjectScriptingTypes.generated.h"

class UCustomizableObject;
class UCustomizableObjectInstance;
class UMaterialInterface;
class USkeletalMesh;

/** A property of a Customizable Object graph node, or a setting of one of its pins, that can be read and set. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingPropertyInfo
{
	GENERATED_BODY()

	/** Name to pass to AddNode and SetNodeProperties, or to SetPinProperties for a pin setting. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** C++ type of the property, e.g. "float" or "FString", with its size for a static array, e.g. "FLayoutSettings[4]": its Value is
	 * then the list of its elements, "(Element0,Element1,...)". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Type;

	/** Value in Unreal text export format, which AddNode, SetNodeProperties and SetPinProperties accept back. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Value;

	/** True if the details panel shows the property. Others are set by the node's details customization (e.g. a component name).
	 * Always true for pin settings, false for layout settings (the layout editor edits them). */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsInDetailsPanel = false;

	/** True if Value differs from that of a new node of the same type, or of a new pin setting, layout or object. Copying
	 * only the modified values gives the same result. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsModified = false;

	/** True if the details panel shows the property without letting it be edited now: read-only, disabled by another value
	 * (its EditCondition, e.g. a reshape setting while bReshapeVertices is false) or by the state of the node (e.g. the
	 * PinMode of a linked pin). Setting it raises, unless the same call also sets the values that enable it, as a user can
	 * enable a property, set it, and disable it again. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsReadOnly = false;
};

/** A block of a UV layout: a rectangle of grid cells. Cell (0,0) is the top left one, at UV (0,0); X follows U, Y follows V. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingLayoutBlockInfo
{
	GENERATED_BODY()

	/** Id the block functions take: 32 hex digits. Empty for automatic blocks, which are not stored. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Id;

	/**
	 * The fields SetLayoutBlockProperties sets: Min (top left cell, e.g. "(X=0,Y=0)"), Max (bottom right corner, excluded),
	 * Priority (Fixed PackingStrategy only), bReduceBothAxes, bReduceByTwo and Mask (a texture asset, "None" if none or generated).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPropertyInfo> Properties;

	/** True if the block has a mask: Mask, or one the UVIslands AutomaticBlocksStrategy generates. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bHasMask = false;
};

/**
 * A UV layout, as the node's layout editor edits it: the grid a mesh's textures are packed into and its blocks, on a mesh pin
 * (one per UV channel), or the blocks a modifier edits or removes (e.g. the blocks an Edit Mesh Section patches).
 */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingLayoutInfo
{
	GENERATED_BODY()

	/** LayoutIndex the layout functions take. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	int32 Index = 0;

	/** UV channel of the mesh the layout is for. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	int32 UVChannel = 0;

	/**
	 * The settings SetLayoutProperties sets: GridSize and MaxGridSize (e.g. "(X=8,Y=8)"), PackingStrategy ("Resizable", "Fixed"
	 * or "Overlay"), AutomaticBlocksStrategy ("Rectangles", "UVIslands" or "Ignore"), AutomaticBlocksMergeStrategy,
	 * BlockReductionMethod, bIgnoreUnassignedVertexWarning and FirstLODToIgnore.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPropertyInfo> Properties;

	/** The layout's blocks, which the block functions edit by Id. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingLayoutBlockInfo> Blocks;
};

/** What the layout editor shows of a UV layout's mesh: the cells its UVs fall in, and the automatic blocks. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingLayoutUVInfo
{
	GENERATED_BODY()

	/** The layout's GridSize, which the cells are in. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FIntPoint GridSize = FIntPoint::ZeroValue;

	/**
	 * Cells the mesh's vertices fall in, as compiling assigns vertices to blocks: UV (U,V) is in cell (floor(U * GridSize.X),
	 * floor(V * GridSize.Y)), clamped to the grid. For a modifier's layout, the UVs of the layout it modifies. Empty if there
	 * is no mesh, it cannot be loaded, it lacks the layout's LOD, section or UV channel, or the user cannot see its folder
	 * (or the folder of the object holding the modified layout).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FIntPoint> UsedCells;

	/**
	 * UsedCells no block covers. Compiling makes automatic blocks for the UV islands fully outside every block (none with the
	 * Ignore AutomaticBlocksStrategy, which drops their UVs), and squashes an island partly in a block into the block holding
	 * most of its vertices.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FIntPoint> UnassignedCells;

	/** For a modifier's layout: the node whose layout the UVs are from, empty if none was found. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString UVsSourceNode;

	/** For a modifier's layout: the object holding UVsSourceNode. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString UVsSourceAsset;

	/** The blocks compiling makes for the UVs outside every block, which AddAutomaticLayoutBlocks adds. Empty without a mesh
	 * or with the Ignore strategy. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingLayoutBlockInfo> AutomaticBlocks;
};

/** A pin of a Customizable Object graph node. Its settings and editing options are in its node's PinDetails. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingPinInfo
{
	GENERATED_BODY()

	/** Pin path, usable in every function that takes a PinPath: "NodeName.PinName", or "NodeName.PinName#N" when the node
	 * has several pins of this direction named PinName. Pin names are compared ignoring case, as Mutable does: a path can
	 * read with another case once an undo gives a pin its name back (e.g. "Object" as "object"), and the functions that
	 * take a pin path accept a PinName without "#N" in any case. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Path;

	/** Name of the pin, compared ignoring case, as in its Path. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** "Input" or "Output". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Direction;

	/** Pin category, e.g. "mesh", "material" or "float". Only pins of compatible types can be linked. Pin types are compared
	 * ignoring case, as Mutable does: a pin can hold its type with another case (e.g. "Modifier" once an undo gives the name
	 * back, or in an older graph). */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString PinType;

	/** Paths of the pins linked to this pin, in the order they were linked (AddLink adds at the end), which can matter: e.g. the
	 * options of an Object Group node follow the order of the links to its Objects pin. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> LinkedPinPaths;
};

/** The settings and editing options of a pin of a Customizable Object graph node. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingPinDetails
{
	GENERATED_BODY()

	/** Path of the pin, as its FCustomizableObjectScriptingPinInfo::Path. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Path;

	/** Name the graph editor shows. Functions also accept it in place of the pin's Name. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString DisplayName;

	/** Pin sub-category, empty if none. Compared ignoring case, as FCustomizableObjectScriptingPinInfo::PinType. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString PinSubType;

	/** The types SetPinType can change the pin to, as the node lists them (GetPinAllowedTypes), including its own. Empty if the
	 * node lists none. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FName> AllowedPinTypes;

	/** The subtypes SetPinType can change the pin to, as the node lists them (GetPinAllowedSubTypes), including its own. Empty if
	 * the node lists none. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FName> AllowedPinSubTypes;

	/** Name typed in the pin's name box in the graph editor, e.g. the morph a Mesh Morph Stack Definition input applies.
	 * Only for pins with bCanRename. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString EditableName;

	/** The pin's settings, which SetPinProperties sets, as the node's Pin Viewer edits them: e.g. the PinMode ("Texture Parameter
	 * Mode") of a Mesh Section's texture pin. Empty for pins without settings. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPropertyInfo> Properties;

	/** Number of UV layouts of a mesh pin, one per UV channel. Read them with GetLayoutInfo. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	int32 NumLayouts = 0;

	/** True if the pin accepts several links. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsArray = false;

	/** True if the pin is hidden, as the Pin Viewer's visibility box sets it (SetPinHidden). */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsHidden = false;

	/** True if SetPinName can set the pin's EditableName. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bCanRename = false;

	/** True if RemovePin can remove the pin, e.g. a pin added with AddPin. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bCanRemove = false;

	/**
	 * True if the node no longer has the pin, which it keeps for its links, as the graph editor shows it in red: a pin its
	 * node rebuilt away while it was linked (e.g. a Texture Interpolate's "Target 1" once its NumTargets is 1). Its path has
	 * its name followed by " (orphaned)", and "#N" when another pin of its direction has that path. Only its links can be
	 * removed, with RemoveLink or RemoveAllLinks. The node's next rebuild gives its links to a new pin of the same name, or
	 * removes it if it has none.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsOrphaned = false;
};

/** A node of a Customizable Object graph, or a comment. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingNodeInfo
{
	GENERATED_BODY()

	/** Node name, unique within its graph, usable in every function that takes a NodeName. E.g. "CustomizableObjectNodeObject_0". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** Node type, as ListNodeTypes returns it. E.g. "UCustomizableObjectNodeFloatParameter". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString NodeType;

	/** Title the graph editor shows. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Title;

	/**
	 * Id of the node, which a new or copied node gets anew. Modifiers select the nodes they edit by tag, and a node's own
	 * tag is "MutableInternalTag_<Guid>" (Guid in digits format): it is the value a modifier's RequiredTags holds for a
	 * Mesh Section or Extend Mesh Section node picked in its details panel. A graph rebuilt node by node must change those
	 * values to the new nodes' Guids, or its modifiers edit nothing.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FGuid Guid;

	/** Graph editor position, layout only. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FVector2D Position = FVector2D::ZeroVector;

	/** Text of a comment box, or the comment bubble shown above any other node. Set it with SetNodeComment. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Comment;

	/** Width and height of a comment box. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FVector2D CommentSize = FVector2D::ZeroVector;

	/** Color of a comment box. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FLinearColor CommentColor = FLinearColor::White;

	/** For an External Pin node: path of the object of the Expose Pin node it takes its value from. Set it with SetExternalPinSource. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString ExternalPinSourceObject;

	/** For an External Pin node: name of the Expose Pin node it takes its value from, empty if none. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString ExternalPinSourceNode;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPinInfo> Pins;

	/** The settings and editing options of the node's pins, in the order of Pins. Only filled by the functions returning a single node. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPinDetails> PinDetails;

	/** Only filled by the functions returning a single node. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPropertyInfo> Properties;

	/** Number of the node's own UV layouts (e.g. an Edit Mesh Section's). Read them with GetLayoutInfo. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	int32 NumLayouts = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsComment = false;

	/** False for a node RemoveNodes refuses, e.g. the base Object node. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bCanDelete = true;

	/** True if AddPin can add pins to the node: it has an "Add pin" button in the graph editor. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bCanAddPin = false;
};

/** A link from an output pin to an input pin. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingLinkInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString OutputPinPath;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString InputPinPath;
};

/** The graph of a Customizable Object. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingGraphInfo
{
	GENERATED_BODY()

	/** Nodes with their pins, without their properties (see GetNodeInfo). */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingNodeInfo> Nodes;

	/** Every link once. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingLinkInfo> Links;
};

/** A node type that can be added to a Customizable Object graph. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingNodeTypeInfo
{
	GENERATED_BODY()

	/** Identifier to pass to AddNode, e.g. "UCustomizableObjectNodeFloatParameter". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString NodeType;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString DisplayName;

	/** Graph editor context menu category. Empty if the node is not in the menu, or at its root (e.g. a Reroute node). */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Category;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString ToolTip;

	/** Pins of a new node. Some nodes add pins later, from their properties (e.g. a Skeletal Mesh node from its mesh). Only filled by GetNodeTypeInfo. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPinInfo> Pins;

	/** The settings and editing options of those pins, in the order of Pins. Only filled by GetNodeTypeInfo. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPinDetails> PinDetails;

	/** Settable properties, with the values of a new node. Only filled by GetNodeTypeInfo. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPropertyInfo> Properties;

	/**
	 * True if the graph editor's context menu offers the node type. Types it does not offer are legacy ones kept to load old
	 * graphs (e.g. the type-specific switches, replaced by UCONodeSwitch with a PinType) or nodes the editor creates itself
	 * (e.g. the base Object node).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsInContextMenu = false;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsExperimental = false;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsDeprecated = false;
};

/** A parameter of a compiled Customizable Object. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingParameterInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** EMutableParameterType name, e.g. "Float", "Enum" or "Color". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Type;

	/** Values of an Enum parameter. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> EnumValues;

	/**
	 * The value of a new instance, to read: an enum option name, an asset path or "None", or a value in Unreal text export
	 * format, e.g. "0.5", "(R=1.000000,G=0.000000,B=0.000000,A=1.000000)", or a struct type and its fields for an
	 * InstancedStruct or Primitive parameter.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString DefaultValue;
};

/** A state of a compiled Customizable Object, as set on its base Object node. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingStateInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** Parameters updated quickly while an instance is in this state. Others can still change, with a full update. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> RuntimeParameters;

	/** All LODs are generated on an instance's first update, without mesh streaming. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bDisableMeshStreaming = false;

	/** Full images are generated on an instance's first update, without texture streaming. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bDisableTextureStreaming = false;

	/** Instances and their temporary data are reused between updates: much faster updates, much more memory. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bLiveUpdateMode = false;

	/** Parameter name to the value it is forced to in this state. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TMap<FString, FString> ForcedParameterValues;
};

/** A Customizable Object asset: its place in a hierarchy and, once compiled, what it exposes. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingObjectInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Path;

	/** Null for a root object. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TObjectPtr<UCustomizableObject> ParentObject;

	/** Name of the Group node of ParentObject's graph the object is attached to. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString ParentGroupNode;

	/**
	 * Settings of the object itself, as the Customizable Object editor's details panel shows them for it (e.g. compile
	 * options such as bUseLegacyLayouts, MeshCompileType and WorkingSet), and the compile options of its Compile Options menu:
	 * OptimizationLevel (None, Maximum) and TextureCompression (None, Fast, HighQuality). Root-only settings are not listed for a
	 * child object.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingPropertyInfo> Properties;

	/** Components, Parameters and States are only known once the object is compiled. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsCompiled = false;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> Components;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingParameterInfo> Parameters;

	/** The states, with the settings the compiled object keeps (not bBuildOnlyFirstLOD or the texture compression strategy). */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingStateInfo> States;
};

/** An input or output of a macro: a pin of the macro's instance nodes, and of the macro graph's Inputs or Outputs node. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingMacroVariableInfo
{
	GENERATED_BODY()

	/** Unique among the macro's inputs, and among its outputs: an input and an output can have the same Name. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** "Input" or "Output". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Direction;

	/** Pin type, as AddMacroVariable takes it, e.g. "mesh". Compared ignoring case, as FCustomizableObjectScriptingPinInfo::PinType. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FName PinType;
};

/** A macro of a Macro Library: a reusable graph, used in Customizable Objects through Macro Instance nodes. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingMacroInfo
{
	GENERATED_BODY()

	/** Unique within its library, ignoring case. The macro functions address it by Name. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** As the Macro Library editor shows and edits it; set with SetMacroProperties. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Description;

	/** In the order of the instance nodes' input pins. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingMacroVariableInfo> Inputs;

	/** In the order of the instance nodes' output pins. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingMacroVariableInfo> Outputs;
};

/** A Macro Library and its macros. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingMacroLibraryInfo
{
	GENERATED_BODY()

	/** In the order of the Macro Library editor's list. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingMacroInfo> Macros;
};

/** The outcome of compiling a Customizable Object. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingCompileResult
{
	GENERATED_BODY()

	/** "Success", "Warnings", "Errors" or "Unknown". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Result;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bIsCompiled = false;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> Errors;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> Warnings;
};


/** A parameter of a Customizable Object instance, with its value. Its type, values and default are the object's (GetCustomizableObjectInfo). */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingInstanceParameterInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** The instance's value, to read, in the format of the object parameter's DefaultValue. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Value;
};

/** A Customizable Object instance: its object, state and parameter values. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingInstanceInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Path;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TObjectPtr<UCustomizableObject> Object;

	/**
	 * The state set, or the compiled object's first one. Without a compiled object (GetCustomizableObjectInfo's bIsCompiled),
	 * empty if none is set. The object's states are in its GetCustomizableObjectInfo.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString CurrentState;

	/** Every parameter of the compiled object, with the instance's value. Without a compiled object, only the values the instance set. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingInstanceParameterInfo> Parameters;
};

/** A component an instance update generated. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingInstanceComponentInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FString Name;

	/** The generated mesh: transient, not saved with the instance. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TObjectPtr<USkeletalMesh> SkeletalMesh;

	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<TObjectPtr<UMaterialInterface>> OverrideMaterials;

	/** The overlay material of the whole component. Null without one. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TObjectPtr<UMaterialInterface> OverlayMaterial;

	/** Overlay materials of the mesh's material slots, by slot index. Null for a slot without one. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<TObjectPtr<UMaterialInterface>> OverlayMaterials;
};

/** The outcome of an update of an instance, and what it generated. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingInstanceResult
{
	GENERATED_BODY()

	/**
	 * Success or Warning when the update succeeded, or an error such as Error or ErrorDiscarded (the update was discarded, e.g.
	 * mutable.GenerateInstancesWithinRange is set and no component uses the instance). An update that had nothing to regenerate,
	 * or that a newer update of the instance replaced, reports what the instance generated last: Success or Error.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	EUpdateResult Result = EUpdateResult::Success;

	/** The components the update generated. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FCustomizableObjectScriptingInstanceComponentInfo> Components;

	/**
	 * The parameters that had an effect with the instance's values; the others did not, e.g. the options of a hidden part.
	 * Empty if the update failed or did not compute them. Updates by UpdateCustomizableObjectInstance, a Set...Parameter
	 * function or the instance editor compute them.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> RelevantParameters;
};


/** The outcome of a bake of an instance. */
USTRUCT(BlueprintType)
struct FCustomizableObjectScriptingInstanceBakeResult
{
	GENERATED_BODY()

	/**
	 * False if the object could not be compiled, the instance could not be updated, an asset could not be saved, or the editor
	 * was baking another instance: see the log.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	bool bSucceeded = false;

	/** Paths of the assets the bake saved, new or overwritten, e.g. "/Game/Baked/SK_Character_Body". */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	TArray<FString> SavedAssets;
};

/** Completes with the outcome of an asynchronous compilation (CompileCustomizableObject). */
UCLASS(BlueprintType, MinimalAPI)
class UCustomizableObjectScriptingCompileAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** A single struct named Value: UAsyncFunctionResult finds the result by that name to serialize it (GetValueAsJson) and to
	 * describe it (GetValueJsonSchema) for the toolset and MCP callers, which get null without it. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FCustomizableObjectScriptingCompileResult Value;

	bool SetValue(FCustomizableObjectScriptingCompileResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Completes with the outcome of an update of an instance (UpdateCustomizableObjectInstance). */
UCLASS(BlueprintType, MinimalAPI)
class UCustomizableObjectScriptingInstanceUpdateAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** Named Value, as UCustomizableObjectScriptingCompileAsyncResult's: the toolset and MCP callers get the result by that name. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FCustomizableObjectScriptingInstanceResult Value;

	bool SetValue(FCustomizableObjectScriptingInstanceResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Completes with the outcome of a bake of an instance (BakeCustomizableObjectInstance). */
UCLASS(BlueprintType, MinimalAPI)
class UCustomizableObjectScriptingInstanceBakeAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** Named Value, as UCustomizableObjectScriptingCompileAsyncResult's: the toolset and MCP callers get the result by that name. */
	UPROPERTY(BlueprintReadOnly, Category = "Mutable")
	FCustomizableObjectScriptingInstanceBakeResult Value;

	bool SetValue(FCustomizableObjectScriptingInstanceBakeResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};
