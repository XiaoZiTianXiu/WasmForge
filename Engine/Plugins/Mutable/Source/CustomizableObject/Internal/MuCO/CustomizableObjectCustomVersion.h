// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#define UE_API CUSTOMIZABLEOBJECT_API

struct FGuid;

// Custom serialization version for assets/classes in the CustomizableObject and CustomizableObjectEditor modules
struct FCustomizableObjectCustomVersion
{
	enum Type
	{
		// Before any version changes were made in the plugin
		BeforeCustomVersionWasAdded = 0,

		FixBlueprintPinsUseRealNumbers,

		NodeExposePinOnNameChangedDelegateAdded,

		GroupProjectorPinTypeAdded,

		AutomaticNodeMaterial,
		
		AutomaticNodeMaterialPerformance,

		LayoutClassAdded,

		AutomaticNodeMaterialPerformanceBug,

		PinsNamesImageToTexture,

		BugPinsSwitch,

		PostLoadToCustomVersion, // Wrapped old backwards compatible code that was located at PostLoads inside this custom version.

		AutomaticNodeMaterialUXImprovements,

		ExtendMaterialOnlyMutableModeParameters,

		ExtendMaterialOnlyMutableModeParametersBug,
		
		ExtendMaterialRemoveImages,
		
		EditMaterialOnlyMutableModeParameters, // Force refresh to avoid having Images which are not in Mutable mode.

		GroupProjectorIntToScalarIndex,

		FixBlueprintPinsUseRealNumbersAgain,

		NodeMaterialAddTablePin,

		MorphMaterialAddFactorPin,

		NodeSkeletalMeshCorruptedPinRef,

		CustomizableObjectInstanceDescriptor,
		
		DescriptorBuildParameterDecorations,

		DescriptorMultilayerProjectors,

		DeformSkeletonOptionsAdded,

		GroupProjectorImagePin,

		GroupProjectorImagePinRemoved,

		StateTextureCompressionStrategyEnum,

		AddedTableNodesTextureMode,
		
		ConvertAnimationSlotToFName,

		RemovedParameterDecorations,

		AutomaticNodeSkeletalMesh,

		AutomaticNodeSkeletalMeshPinDataOuter,

		AutomaticNodeSkeletalMeshPinDataUProperty,

		EditMaterialMaskPinDesync, // MTBL-979
		
		IgnoreDisabledSections,

		SkeletalMeshNodeDefaultPinWithoutPinData,
		
		AddedTableMaterialSwitch,

		FixPinsNamesImageToTexture2,

		MeshReshapeVertexColorUsageSelection,

		DeduplicateNodeVariant,

		TextureCompressionEnum,

		NodeTextureParameterDefaultToReferenceValue,

		NodeVariationSerializationIssue, // The parent class and child classes had a member with the same name. Unreal was serialized the member from the child class but deserialized it to the parent class.

		RegenerateNodeObjectsIds,

		NodeMaterialPinDataImageDetails,

		CustomizableObjectStateHasSeparateNeverStreamFlag,

		CustomizableObjectNodeHasSeparateNeverStreamFlag,

		AddedColumnIdDataToTableNodePins,

		AddedAnyTextureTypeToPassThroughTextures,

		ProjectorNodesDefaultValueFix,

		StateUIMetadata,

		AddedRenameOptionToParameterNodes,

		CompilationOptions,

		NodeTablePinViewer,

		NewComponentOptions,

		NodeMaterialTypedImagePins,

		FixedMultilayerMaterialIds,

		UseUVRects, // Instead of pointing at layout blocks in the edited parent, define custom absolute UV layout rects.

		AddModifierPin, // Move the modifiers output pin from Material to Modifier

		CorrectlySerializeTableToParamNames,

		MovedCompatibilityFromPostBackwardsCompatibleFixup,

		FixModifierPin, 

		ConvertEditAndExtendToModifiers,

		NodeComponentMesh, // Moved LOD pins from NodeObject to NodeComponentMesh.

		MergeNodeComponents,
		
		UnifyRequiredTags,

		MaterialPinsRename, // Moved from "Material" to "Mesh Section"

		MoveLayoutToNodeSkeletalMesh, // Move the layouts from the NodeLayout to the NodeSkeletalMesh

		RemoveNodeLayout,

		ComponentsArray,

		FixMaterialPinsRename,

		ModifierClipWithMeshCleanup,

		RealTimeMorphTargetOverrideDataStructureRework,
		
		FixAutomaticBlocksStrategyLegacyNodes,

		SnapToBoneComponentIndexToName,

		SetDisplayNamePropertyAsPinNameOfTableNodes,

		FixedNoPinsInRerouteNodes,

		TableNoneOptionsMovedToUnrealCode,

		UpdatedNodesPinName,

		UpdatedNodesPinName2,

		UpdatedNodesPinName3,

		TextureVariationsToVariations,

		MovedLODSettingsToMeshComponentNode,

		AddedTableNodeCompilationFilters,

		ChangedComponentsInheritance,

		ChangedSwitchNodesInputPinsFriendlyNames,

		TableNodeCompilationFilterArray,

		EnableMutableMacros,
			
		EnableMutableMacrosNewVersion,

		BaseObjectNodeNamePin,

		FixMaterialNodeMaterialPinIncorrectLocalization,

		FixStaticMeshNodeLODMaterialDataInvalidation,

		FixStaticMeshNodeLODMaterialDataInvalidationBackOut,

		FixStaticMeshNodeLODMaterialDataInvalidation2,
		
		SetDisplayNamePropertyAsPinNameOfTableNodes2, // Added in order to apply the same fix for cases where the version was skipped

		NodeTextureParameterPassthroughPin,

		PinSkeletalMesh,

		NodeStaticStringRemoveHiddenInputPin,
		
		PassthroughParameter,
		
		MeshSectionNodeInputPinsAsReferences,
		
		WrongVariationNodeInputOrderAfterSerializationFix,
		
		PassthroughSkeletalMeshComponentOverrideSubtypeFix,
		
		PassthroughSkeletalMeshComponentComponentMaterialOverride,
		
		StoreMaterialPinReferenceFromConstantMaterialNode,
		
		StoreOverlayMaterialPinAsReference,

		RemovedOverlayMaterialUpropertyFromSkeletalMeshComponentNode,
		
		NodeModifierTransformInMeshStorePinsAsReferences,
		
		RemovedTypedSwitches,
		
		SkeletalMeshMakeNodeDeprecations, // SKM Component has gotten some responsibilities stripped from it and moved to the new Skeletal Mesh Make node

		TextureFromColorPinCaching,
		
		TextureLayerNodePinCaching,
		
		TextureLayerNodeExplicitLayerTypePins,
		
		CopySKMComponentNameToMakeSKMNode,

		NodeComponentMeshAddToNumLODs,
		
		SkeletalMeshParameterMutableSkeletalMeshPin,

		SkeletalMeshParameterMutableSkeletalMeshPinBackout,
		
		NodeComponentMeshAddToNumLODsBackout,
		
		NodeComponentMeshAddToNumLODsRestore,
		
		SkeletalMeshParameterMutableSkeletalMeshPinRestore,

		ComponentAddSkeletalMeshChangedInputsOrder, // Make the Component Name pin be above the LOD pins of the Component Mesh Add To node.
		
		ComponentAddNodeModifierOutputPin, // Changed the output type of the Component Mesh Add To node from Component to Modifier.
		
		MorphStackCategoryName,
		
		MergerTextureNodes,

		AddMissingOverlayPin,
		
		FixOverrideAndOverlayMaterialPinNames, // Those being different for Overlay/Override was confusing the pin remapper.
		
		MergedSkeletalMeshComponentNodes,

		SkeletalMeshBreakMaterialPinType,

		MorphReshapeMigratedToReshapeNode,
		
		MorphStackDefinition_RemovedMorphAutoPopulate,

		UseLegacyLayouts,
		
		ModifierMorphMeshSection_CacheFactorPin,
		
		MorphStackDefinition_RemoveOrphanMeshPin,

		MeshReshapeBonesToDeformAsFName, // Mesh Reshape node BonesToDeform changed from TArray<FMeshReshapeBoneReference> to TArray<FName>.

		ModifierSkeletalMeshMergeUseSkeletalMeshPin,

		SkeletalMeshComponentAddAnimClassPin, // Added the passthrough Anim Class input pin to the Skeletal Mesh Component node.

		AnimClassPinCategory,

		SkeletalMeshObjectMakeAddPostProcessAnimBPPin,

		MoveSkeletalMeshSettingsToSkeletalMeshObjectMakeNode,

		SkeletalMeshObjectMakeLODSettingsAsset, // Skeletal Mesh Object Make node LOD settings moved from FMutableLODSettings to a USkeletalMeshLODSettings asset.

		MoveSkeletonToSkeletalMeshDependencies,

		SkeletalMeshTransformWithBoneTransformsPose,
		
		UVDensities,

		FloatArithmeticOpMultipleInputs, // The Float Arithmetic Operation node accepts any number of input pins.

		MergedBoolAndOrNodes, // The Bool AND and Bool OR nodes became the Bool Logic Operation node.
		
		MaterialObjectPin, // Added the Material Object output pin to the Material Constant and Material Parameter nodes.

		SkeletalMeshMakeOverlayPin,

		SkeletalMeshModifyNodeSlotNamePins,

		ModifierSkeletalMeshMergeAddedPinName, // The Skeletal Mesh Merge modifier input added by ModifierSkeletalMeshMergeUseSkeletalMeshPin is named "Added", as on new nodes, not "Skeletal Mesh".

		ModifierTargetTagsPinName, // The modifiers tags input is named "Target Tags", as on new nodes, not "Required Tags". A previous fixup was modified which made some COs skip that fix.

		SkeletalMeshBreakOverlayMaterialPin,

		MaterialModifyNodeParameterNamePins, // Each Material Modify node parameter pin is paired with a String pin that can provide the parameter name.

		DescriptorParametersMap,

		SkeletalMeshNodesPostProcessAnimBlueprintPins, // Skeletal Mesh Modify, Make, Break, Object Break and Component nodes get a Post Process Anim Blueprint pin.

		MovedSkeletalMeshObjectMakePostProcessAnimBlueprintPin, // Skeletal Mesh Object Make node loses its Post Process Anim Blueprint pin. After SkeletalMeshNodesPostProcessAnimBlueprintPins: the Component nodes take its connection.

		PassthroughTexturePinsAsObjects, // The passthrough texture pin category has been removed. Its pins, node pin types and macro variables are Texture Object.

		SkeletalMeshModifyNodeOverlayMaterialPins, // Each Skeletal Mesh Modify node material slot group gains an Overlay Material pin, and the node one for the mesh.

		MaterialModifyNodeEmptyPinsLeaveUnchanged, // An unconnected Material Modify parameter pin leaves the parameter unchanged. The pins unconnected before keep resetting it through the Reset To Default pin option.

		UniqueMacroAndVariableNames, // Macro names are unique within a Macro Library, and variable names are unique among a macro's inputs and among its outputs.

		MacroPinsFollowUniqueVariableNames, // The pins of the macro input and output nodes and of the Macro Instance nodes take the variable names made unique by UniqueMacroAndVariableNames.

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	UE_API const static FGuid GUID;

	private:
		FCustomizableObjectCustomVersion() {}
};

#undef UE_API
