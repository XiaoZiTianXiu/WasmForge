// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor.h"
#include "MuCOE/CustomizableObjectScriptingSubsystem.h"
#include "ToolsetRegistry/AgentSkill.h"

#include "MutableAgentSkills.generated.h"

/**
 * Teaches an AI agent to author Customizable Object graphs with the CustomizableObjectEditor.CustomizableObjectScriptingSubsystem
 * toolset. The toolset description already gives the conventions; this adds what is only worth loading for the task:
 * step-by-step recipes, the best practices on what to build, the pitfalls, and the node types by category. Agents find it through ListSkills and load it
 * with GetSkills.
 */
UCLASS()
class UMutableGraphEditingSkill : public UAgentSkill
{
	GENERATED_BODY()

public:
	UMutableGraphEditingSkill()
	{
		Description = TEXT("Creating, deleting or editing a Mutable Customizable Object (CO) and its graph: nodes, pins, parameters, UV layouts, child objects and compilation; Macro Libraries; and instances: setting their parameters, updating and baking them.");
	}

protected:
	virtual FString GeneratePrompt_Implementation(const FString& InitialInstructions) const override
	{
		FString Prompt;
		Prompt += TEXT("You are helping the user build and edit Unreal Engine Mutable Customizable Objects with the tools of the ");
		Prompt += TEXT("CustomizableObjectEditor.CustomizableObjectScriptingSubsystem toolset. Read its description for the naming and value conventions.\n\n");

		Prompt += TEXT("Recipe for a basic object (which nodes to choose is in Best practices):\n");
		Prompt += TEXT("  1. CreateCustomizableObject(AssetPath, ParentObject = null, ParentGroupNode = \"\", bMakeUniqueName = true).\n");
		Prompt += TEXT("  2. GetGraphInfo(Object): the node that cannot be deleted is the base Object node; note its Components input pin path.\n");
		Prompt += TEXT("  3. AddNode a UCONodeComponentSkeletalMesh and AddLink its output pin whose PinType matches to the Components pin.\n");
		Prompt += TEXT("  4. Give the component its mesh from a UCustomizableObjectNodeSkeletalMesh (a fixed mesh) or a\n");
		Prompt += TEXT("     UCustomizableObjectNodeSkeletalMeshParameter (a mesh chosen per instance: set ParameterName only). A mesh used as it\n");
		Prompt += TEXT("     is: link the node's Object output to the component's \"Passthrough Skeletal Mesh\" input; their PinTypes differ\n");
		Prompt += TEXT("     (passThroughParameterSkeletalMesh into passThroughSkeletalMesh), the one link allowed between different PinTypes.\n");
		Prompt += TEXT("     A modified mesh: link the node's \"Skeletal Mesh\" output through the operation nodes into a\n");
		Prompt += TEXT("     UCONodeSkeletalMeshObjectMake, and that node's output to the component.\n");
		Prompt += TEXT("  5. Materials: on a UCONodeSkeletalMeshModify, AddPin adds a slot's pins and SetPinName on its Identifier pin names the\n");
		Prompt += TEXT("     slot. On a UCONodeMaterialModify, AddPin adds a parameter's Value pin (SetPinType sets its type while unlinked) and\n");
		Prompt += TEXT("     Name pin (SetPinName names the parameter); its Material input must be linked.\n");
		Prompt += TEXT("  6. Add parameter nodes (Enum, Float, Color, Texture...) and link them in; to choose between options use a UCONodeSwitch\n");
		Prompt += TEXT("     driven by an Enum parameter.\n");
		Prompt += TEXT("  7. CompileCustomizableObject(Object): fix each reported error and compile again until the result is Success or Warnings.\n");
		Prompt += TEXT("  8. GetCustomizableObjectInfo(Object) lists the parameters and states the compiled object exposes. A clean compile does\n");
		Prompt += TEXT("     not prove the object generates anything: update an instance and check its components (next recipe).\n");
		Prompt += TEXT("A child object (ParentObject, with the name or group name of a Group node of the parent as ParentGroupNode) is only for\n");
		Prompt += TEXT("when the user asks for an Object Group.\n\n");

		Prompt += TEXT("Recipe for an instance:\n");
		Prompt += TEXT("  1. CreateCustomizableObjectInstance(AssetPath, Object, bMakeUniqueName = true).\n");
		Prompt += TEXT("  2. GetCustomizableObjectInstanceInfo(Instance) lists its parameters and values (the object must be compiled to list them all).\n");
		Prompt += TEXT("  3. Set values with the typed functions (SetFloatParameter, SetEnumParameter...) and SetInstanceState. They do not update the instance.\n");
		Prompt += TEXT("  4. UpdateCustomizableObjectInstance(Instance), once after all the changes: its result lists the generated components and\n");
		Prompt += TEXT("     the parameters that had an effect (RelevantParameters). Check that the expected components are there: an update\n");
		Prompt += TEXT("     can succeed with none, and when one fails with no message the reason is in the log.\n");
		Prompt += TEXT("  5. To see it on a mesh in a level, ApplyInstanceToSkeletalMeshComponent(Instance, ComponentName, Component).\n");
		Prompt += TEXT("ExportInstanceParameters / ImportInstanceParameters copy all the values as text, also to an instance of another object.\n");
		Prompt += TEXT("When runtime customization is not needed, or to use Mutable in the editor as a tool to generate skeletal meshes,\n");
		Prompt += TEXT("BakeCustomizableObjectInstance turns an instance into regular assets (skeletal meshes, materials, textures); it saves them.\n\n");

		Prompt += TEXT("Best practices:\n");
		Prompt += TEXT("These rules say what to build. When the user leaves the choices to you, take the first option that fits in each\n");
		Prompt += TEXT("numbered list. Stop and ask the user only where a rule says ASK.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Goal of the object:\n");
		Prompt += TEXT("  - Runtime customization is the default, and rules marked [runtime] only apply to it. The other goal is an editor\n");
		Prompt += TEXT("    pipeline, where the instance is baked into regular assets. If the goal is not clear, ASK once.\n");
		Prompt += TEXT("  - When no runtime customization is needed, recommend baking and let the user decide. Never bake unprompted, and\n");
		Prompt += TEXT("    confirm the output path first: baking overwrites assets.\n");
		Prompt += TEXT("  - Avoid data cooked in Mutable's own format (baked mesh sections and textures): keep assets as Unreal objects.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Meshes:\n");
		Prompt += TEXT("  1. Not modified: the Object output to the component. Nothing is converted.\n");
		Prompt += TEXT("  2. Modified: the \"Skeletal Mesh\" output and the Skeletal Mesh operation nodes, ending in a Skeletal Mesh Object Make.\n");
		Prompt += TEXT("  3. Mesh Section level (per-section mesh pins, Mesh Section, Skeletal Mesh Make): only when the user asks for a feature\n");
		Prompt += TEXT("     that only exists there (Remove Mesh, Morph Stack, Mesh Pose, Clip Morph, Clip With UV Mask, Remove Mesh Blocks, UV\n");
		Prompt += TEXT("     layout edits). If a request needs one the user did not ask for, or fits none of these options, ASK.\n");
		Prompt += TEXT("  - Never link a per-section mesh pin outside option 3: it bakes a mesh, or loads the whole LOD again for every section.\n");
		Prompt += TEXT("  - Modifiers only act on Mesh Sections (except the Skeletal Mesh Merge modifier): use one when no node does the job,\n");
		Prompt += TEXT("    which means option 3. An Extend or Edit Mesh Section modifier takes its pins from its ReferenceMaterial.\n");
		Prompt += TEXT("  - Clip with primitives rather than with meshes.\n");
		Prompt += TEXT("  - Meshes merged together must share their skeleton's root bone, or the update fails with the reason only in the log.\n");
		Prompt += TEXT("  - [runtime] A Skeletal Mesh Object Make needs LODSettings_V2 (LOD streaming, minimum LOD per platform): ASK for the\n");
		Prompt += TEXT("    asset if the user named none. Its other asset properties are optional.\n");
		Prompt += TEXT("  - Set a Skeletal Mesh Object Make's NumLODs (1 by default) to the LODs wanted, no more than its source meshes have.\n");
		Prompt += TEXT("  - For another LOD behaviour (a front end), switch between two Skeletal Mesh Object Make nodes instead of using a state.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Textures:\n");
		Prompt += TEXT("  1. Not modified: the \"Passthrough Texture\" output.\n");
		Prompt += TEXT("  2. Chosen per instance: a Texture Parameter.\n");
		Prompt += TEXT("  3. Modified: a Material Modify texture pin fed by texture nodes. An input that changes is a Texture Parameter; one\n");
		Prompt += TEXT("     that is always the same texture is a fixed Texture node, the only baked texture that is accepted.\n");
		Prompt += TEXT("  - If a modified result never changes, recommend baking that branch into an asset; never bake many combinations.\n");
		Prompt += TEXT("  - A Material Break texture output over a fixed Material node also bakes a texture: avoid it.\n");
		Prompt += TEXT("  - A generated texture takes its format, size and streaming from a reference texture. A Texture Parameter whose\n");
		Prompt += TEXT("    \"Texture\" output is used needs its ReferenceValue (ASK if the user named none; without it the texture is 1x1). A\n");
		Prompt += TEXT("    Material Modify pin can leave ReferenceTexture empty, with a warning if the compiler finds none.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Materials:\n");
		Prompt += TEXT("  - Feed a Material Modify from a fixed Material node, a Material Parameter or the mesh's own material (a Skeletal Mesh\n");
		Prompt += TEXT("    Break slot output), linking only what changes. PinType \"material\" is a Mesh Section; \"materialAsset\" is a material.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Parameters:\n");
		Prompt += TEXT("  - [runtime] Skeletal Mesh, Texture, Material and Anim Class parameters: no DefaultValue, as it loads with the object\n");
		Prompt += TEXT("    whatever the instance sets; and no ReferenceValue on a Skeletal Mesh Parameter, as it is for Mesh Section level.\n");
		Prompt += TEXT("  - A parameter left unset is valid. A mesh merged into a base is then skipped, which is how to make an optional part;\n");
		Prompt += TEXT("    a mesh that is a component's whole input leaves it empty; a Texture Parameter's \"Texture\" output gives a checker\n");
		Prompt += TEXT("    texture; a Material Parameter on a slot gives the default material. Guard the last two, and a part that also\n");
		Prompt += TEXT("    changes the base (with a hat: clip, then merge), with an Is Null node and a Conditional.\n");
		Prompt += TEXT("  - To choose between assets: an Enum Parameter linked straight to a Switch of the object PinType\n");
		Prompt += TEXT("    (passThroughSkeletalMesh for meshes, which also takes the Object outputs of mesh nodes). Only the chosen option is\n");
		Prompt += TEXT("    loaded.\n");
		Prompt += TEXT("  - Paths set on soft reference properties are not checked: make sure the asset exists.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Tables:\n");
		Prompt += TEXT("  - Use them for plain values (colors, numbers). Texture column: set the pin's ImageMode to passthrough before linking\n");
		Prompt += TEXT("    it. Mesh, pose and material columns: Mesh Section level only (Meshes option 3). Never link a Table material pin to\n");
		Prompt += TEXT("    anything but a Mesh Section's material pin: the compile can crash the editor.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("States:\n");
		Prompt += TEXT("  - [runtime] Keep mesh and texture streaming enabled in the first state, the default one. Use a state only for what\n");
		Prompt += TEXT("    nodes cannot do: RuntimeParameters (65 at most), TextureCompressionStrategy, bLiveUpdateMode, bDisableTextureStreaming.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Graph size:\n");
		Prompt += TEXT("  - Use a macro only for something repeated, when it removes nodes.\n");
		Prompt += TEXT("  - Split a big graph into objects of their own, not children: a UCustomizableObjectNodeExposePin (PinType and Name\n");
		Prompt += TEXT("    set in AddNode) publishes a result, and a UCustomizableObjectNodeExternalPin of the same PinType reads it after\n");
		Prompt += TEXT("    SetExternalPinSource. Compile the object that reads, and again after any change in the other: a missing or\n");
		Prompt += TEXT("    changed source gives no error.\n");
		Prompt += TEXT("\n");
		Prompt += TEXT("Tell the user:\n");
		Prompt += TEXT("  - [runtime] On consoles, a texture given to a Texture Parameter whose \"Texture\" output is used needs \"Do not tile\n");
		Prompt += TEXT("    during cook\".\n");
		Prompt += TEXT("  - [runtime] A mesh given to a Skeletal Mesh Parameter needs a high NoRefStreamingLODBias (8 always works), or its LODs\n");
		Prompt += TEXT("    stream in while unused.\n");
		Prompt += TEXT("  - A wrong setting on an asset outside the object: report it, and change it only if asked.\n\n");

		Prompt += TEXT("Pitfalls:\n");
		Prompt += TEXT("  - Take property names from GetNodeTypeInfo, never from memory: many come from base classes (parameter nodes use ParameterName, not Name).\n");
		Prompt += TEXT("  - Values are export text strings; a whole value must parse (\"0.5\", not \"half\" or \"0.5 cm\"). Read them back with GetNodeInfo.\n");
		Prompt += TEXT("  - Setting some properties (a mesh, a switch's type) rebuilds the node's pins: call GetNodeInfo again before linking.\n");
		Prompt += TEXT("  - GetGraphInfo lists each pin's path, type and links only. Its settings and editing options (Properties, AllowedPinTypes,\n");
		Prompt += TEXT("    bIsHidden, bCanRename, bCanRemove, NumLayouts...) are in the node's PinDetails, which GetNodeInfo returns.\n");
		Prompt += TEXT("  - Pins can have settings (SetPinProperties) and be hidden (SetPinHidden). At Mesh Section level, a texture pin only takes\n");
		Prompt += TEXT("    images from projections or modifiers if its PinMode is Mutable (or Default with the node's TextureParametersMode\n");
		Prompt += TEXT("    Mutable); otherwise the compiler drops them, and their parameters, silently. Set PinMode before linking the pin: it\n");
		Prompt += TEXT("    cannot change on a linked pin.\n");
		Prompt += TEXT("  - UV layouts: a mesh pin has a layout per UV channel (NumLayouts) that sets how its textures are packed. The layout\n");
		Prompt += TEXT("    (LayoutIndex 0) of an Edit Mesh Section or Remove Mesh Blocks selects what it changes: a new one has no blocks, so it\n");
		Prompt += TEXT("    does nothing. Blocks are rectangles of grid cells (Min included, Max excluded, (0,0) top left). Read with GetLayoutInfo\n");
		Prompt += TEXT("    and GetLayoutUVInfo (UnassignedCells: uncovered cells); edit with AddLayoutBlock, SetLayoutBlockProperties,\n");
		Prompt += TEXT("    RemoveLayoutBlocks (by Id) and SetLayoutProperties (GridSize, strategies).\n");
		Prompt += TEXT("  - Compile options are settings of the object itself (GetCustomizableObjectInfo Properties, SetCustomizableObjectProperties):\n");
		Prompt += TEXT("    most are set on the root object, which its children compile with (e.g. bUseLegacyLayouts changes how textures are\n");
		Prompt += TEXT("    packed); a child sets MeshCompileType and the WorkingSet of objects to compile with it.\n");
		Prompt += TEXT("  - Set a node type's preset (e.g. a switch's PinType) in AddNode's Properties.\n");
		Prompt += TEXT("  - A property with bIsReadOnly is disabled in the details panel, often by another value (e.g. a reshape node's bone\n");
		Prompt += TEXT("    settings need bReshapePose): set it in the same call as the values that enable it. To copy a node, copy the\n");
		Prompt += TEXT("    properties with bIsModified: the others already have a new node's values.\n");
		Prompt += TEXT("  - Errors list the valid alternatives: use them to correct the call instead of guessing.\n");
		Prompt += TEXT("  - Instance values are not checked against the object: a wrong parameter name or type is only a warning when updating.\n");
		Prompt += TEXT("    Take names, types and enum options from GetCustomizableObjectInfo.\n");
		Prompt += TEXT("  - Layout: the graph flows right to left. The base Object node is the rightmost one; each node goes left of the node it\n");
		Prompt += TEXT("    feeds, with a clear gap of about 120 units. Each component owns a horizontal band, below the previous component's:\n");
		Prompt += TEXT("    its main chain runs level with it and the other inputs go below, level with the pin they feed. Set positions with\n");
		Prompt += TEXT("    AddNode's Position, or SetNodePosition once the links exist (Y grows downwards). A node is about 70 units tall plus 26\n");
		Prompt += TEXT("    per visible pin. Widths: Skeletal Mesh Component 350, Skeletal Mesh Object Make 315, Material Parameter 275, Enum\n");
		Prompt += TEXT("    Parameter 240, Switch 180, Skeletal Mesh Parameter about 430.\n");
		Prompt += TEXT("  - Some nodes have pins with the same name, told apart by \"#N\" and PinType: the two \"Skeletal Mesh\" outputs of the fixed\n");
		Prompt += TEXT("    Skeletal Mesh node, and the \"Material\" input and output of a Material Modify.\n");
		Prompt += TEXT("  - Some pins are not created by properties but added by hand: on a node with bCanAddPin, AddPin adds one as its \"Add pin\"\n");
		Prompt += TEXT("    button does (e.g. LOD 1 of a Skeletal Mesh Make, each morph input of a Mesh Morph Stack Definition). A pin with\n");
		Prompt += TEXT("    bCanRename has a name box: set it with SetPinName (e.g. the morph a morph input applies). RemovePin removes pins\n");
		Prompt += TEXT("    with bCanRemove.\n");
		Prompt += TEXT("  - Comments: AddComment frames a group of nodes (start about 50 above and to the left of them) and SetNodeComment explains\n");
		Prompt += TEXT("    one node. AddNode does not create comment boxes; SetNodeProperties changes a box's NodeWidth, NodeHeight, color and font.\n");
		Prompt += TEXT("  - Macro Libraries hold macros: reusable graphs whose variables (inputs and outputs) are the pins of their Macro Instance\n");
		Prompt += TEXT("    nodes. CreateMacroLibrary creates one and GetMacroLibraryInfo reads it. Edit macros by Name (AddMacro, RemoveMacro,\n");
		Prompt += TEXT("    SetMacroProperties) and their variables (AddMacroVariable, RemoveMacroVariable, SetMacroVariableProperties); names are\n");
		Prompt += TEXT("    unique, and the errors list the valid pin types (e.g. \"mesh\"). Edit a macro's graph with the graph functions, passing\n");
		Prompt += TEXT("    GetMacro's result: its fixed Inputs and Outputs nodes have a pin per variable. Elsewhere a macro is its Name (a Macro\n");
		Prompt += TEXT("    Instance's ParentMacro).\n");
		Prompt += TEXT("  - Nothing is saved, except by BakeCustomizableObjectInstance: tell the user to save the assets when the work is done.\n\n");

		Prompt += TEXT("Node types the graph editor's context menu offers, by menu category:\n");
		if (UCustomizableObjectScriptingSubsystem* Scripting = GEditor ? GEditor->GetEditorSubsystem<UCustomizableObjectScriptingSubsystem>() : nullptr)
		{
			TMap<FString, TArray<FString>> TypesByCategory;
			TArray<FString> NotInMenu;
			for (const FCustomizableObjectScriptingNodeTypeInfo& NodeType : Scripting->ListNodeTypes(FString(), /*bOnlyRecommended*/ false))
			{
				if (NodeType.bIsExperimental || NodeType.bIsDeprecated)
				{
					continue;
				}

				if (!NodeType.bIsInContextMenu)
				{
					NotInMenu.Add(NodeType.NodeType);
					continue;
				}

				TypesByCategory.FindOrAdd(NodeType.Category.IsEmpty() ? TEXT("(menu root)") : NodeType.Category)
					.Add(FString::Printf(TEXT("%s (%s)"), *NodeType.NodeType, *NodeType.DisplayName));
			}
			TypesByCategory.KeySort(TLess<FString>());
			for (const TPair<FString, TArray<FString>>& Category : TypesByCategory)
			{
				Prompt += FString::Printf(TEXT("  %s: %s\n"), *Category.Key, *FString::Join(Category.Value, TEXT(", ")));
			}
			Prompt += TEXT("Not in the context menu, legacy types kept to load old graphs or nodes the editor creates itself; only expect them in existing graphs:\n  ");
			Prompt += FString::Join(NotInMenu, TEXT(", "));
			Prompt += TEXT("\n");
		}

		Prompt += TEXT("\n");
		Prompt += InitialInstructions;
		return Prompt;
	}
};
