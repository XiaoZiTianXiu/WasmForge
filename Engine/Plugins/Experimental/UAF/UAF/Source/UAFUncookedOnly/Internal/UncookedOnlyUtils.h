// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "IAnimNextRigVMGraphInterface.h"
#include "AssetRegistry/AssetData.h"
#include "Param/ParamType.h"
#include "RigVMCore/RigVMTemplate.h"
#include "StructUtils/InstancedStruct.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "UObject/SoftObjectPath.h"
#include "RigVMModel/RigVMGraph.h"
#include "AnimNextExports.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "UAFAssetRegistryDataVersion.h"
#include "Templates/NonNullPointer.h"

#define UE_API UAFUNCOOKEDONLY_API

class UUAFSharedVariables;
struct FAnimNextSoftVariableReference;
struct FAnimNextVariableReference;
struct FAnimNextGetVariableCompileContext;
struct FAnimNextVariableBindingData;
struct FEdGraphPinType;
struct FWorkspaceOutlinerItemExports;
struct FWorkspaceOutlinerItemExport;
struct FInstancedPropertyBag;
struct FRigVMGraphFunctionData;
struct FRigVMCompileSettings;
struct FRigVMGraphFunctionHeaderArray;
struct FGraphContextMenuBuilder;
struct FRigVMFunction;
struct FAnimNextFunctionReference;
class UEdGraphPin;
class UEdGraphNode;
class UUAFSystem;
class UUAFSystem_EditorData;
class UAnimNextEdGraph;
class URigVMController;
class URigVMGraph;
class UAnimNextEdGraph;
class UUAFRigVMAsset;
class UUAFRigVMAssetEditorData;
class UUAFRigVMAssetEntry;
class URigVMUnitNode;
class UAnimNextControllerBase;
class URigVMCollapseNode;
class URigVMVariableNode;
class URigVMEdGraphNode;

namespace UE::UAF
{
	static const FLazyName AnimNextPublicGraphFunctionsExportsRegistryTag = TEXT("AnimNextPublicGraphFunctions");
	static const FLazyName AnimNextPrivateGraphFunctionsExportsRegistryTag = TEXT("AnimNextPrivateGraphFunctions");
	static const FLazyName ControlRigAssetPublicGraphFunctionsExportsRegistryTag = TEXT("PublicGraphFunctions");
	static const FLazyName AssetRegistryDataVersionTag = TEXT("UAFAssetRegistryDataVersion");
}

namespace UE::UAF::UncookedOnly
{

extern UAFUNCOOKEDONLY_API TAutoConsoleVariable<bool> CVarDumpProgrammaticGraphs;

// Blocks creating the UAF Animation Graph asset and the Run Graph node, from menus and from scripting.
// Hides the Run Asset and Trait Stack nodes from menus. Existing assets still load, compile and run.
extern UAFUNCOOKEDONLY_API TAutoConsoleVariable<bool> CVarHideTraitNodes;

/** Returns true when InStruct is a Run Graph node struct (any version) or derives from one. */
UAFUNCOOKEDONLY_API bool IsRunGraphStruct(const UStruct* InStruct);

/**
 * Overrides CVarHideTraitNodes at ECVF_SetByTemp priority.
 * Returns the tag that identifies the override, for PopHideTraitNodesOverride.
 * Ensures when a higher priority setter, such as the console, keeps the override from taking effect.
 */
UAFUNCOOKEDONLY_API FName PushHideTraitNodesOverride(bool bInHideTraitNodes);

/** Removes an override that PushHideTraitNodesOverride returned, restoring the previous value and priority. */
UAFUNCOOKEDONLY_API void PopHideTraitNodesOverride(FName InOverrideTag);

/**
 * Overrides CVarHideTraitNodes until destroyed, then restores the previous value and priority.
 * Tests use it to create trait-based content, or to check that creation is blocked.
 */
class FScopedHideTraitNodesOverride
{
public:
	explicit FScopedHideTraitNodesOverride(bool bInHideTraitNodes)
		: OverrideTag(PushHideTraitNodesOverride(bInHideTraitNodes))
	{
	}

	~FScopedHideTraitNodesOverride()
	{
		PopHideTraitNodesOverride(OverrideTag);
	}

	UE_NONCOPYABLE(FScopedHideTraitNodesOverride);

private:
	FName OverrideTag;
};

struct FUAFVariableReferenceSite;

// Gathers an asset's variable declarations once and builds the Internal/Local, Input and Output property bags.
// The builder holds views into both constructor arguments - build the bags within their lifetimes.
struct FVariableBagBuilder
{
	UE_API FVariableBagBuilder(const UUAFRigVMAssetEditorData* InEditorData, const FAnimNextGetVariableCompileContext& InCompileContext);

	// Builds the bag backing Internal/Local-scope variable storage
	UE_API FInstancedPropertyBag BuildVariableDefaults() const;

	// Builds the bag declaring Input-scope variables and their default values
	UE_API FInstancedPropertyBag BuildInputVariableDefaults() const;

	// Builds the bag declaring Output-scope variables and their default values.
	UE_API FInstancedPropertyBag BuildOutputVariableDefaults() const;

private:
	TArray<FPropertyBagPropertyDesc> PropertyDescs;
	TArray<TConstArrayView<uint8>> Values;
	TArray<FPropertyBagPropertyDesc> InputPropertyDescs;
	TArray<TConstArrayView<uint8>> InputValues;
	TArray<FPropertyBagPropertyDesc> OutputPropertyDescs;
	TArray<TConstArrayView<uint8>> OutputValues;
};

struct FUtils
{
	static UE_API void CompileVariables(const FRigVMCompileSettings& InSettings, UUAFRigVMAsset* InAsset, FAnimNextGetVariableCompileContext& OutCompileContext);


	static UE_API void CompileVariableBindings(const FRigVMCompileSettings& InSettings, UUAFRigVMAsset* InAsset, TArray<URigVMGraph*>& OutGraphs);

	static UE_API void RecreateVM(UUAFRigVMAsset* InAsset);

	// Get the corresponding asset from an asset's editor data (casts the outer appropriately)
	static UE_API UUAFRigVMAsset* GetAsset(UUAFRigVMAssetEditorData* InEditorData);

	template<typename AssetType, typename EditorDataType>
	static AssetType* GetAsset(EditorDataType* InEditorData)
	{
		using NonConstEditorDataType = std::remove_const_t<EditorDataType>;
		return CastChecked<AssetType>(GetAsset(const_cast<NonConstEditorDataType*>(InEditorData)));
	}

	// Get the corresponding editor data from an asset (casts the editor data appropriately)
	static UE_API UUAFRigVMAssetEditorData* GetEditorData(UUAFRigVMAsset* InAsset);
	static UE_API const UUAFRigVMAssetEditorData* GetEditorData(const UUAFRigVMAsset* InAsset);

	template<typename EditorDataType, typename AssetType>
	static EditorDataType* GetEditorData(AssetType* InAsset)
	{
		using NonConstAssetType = std::remove_const_t<AssetType>;
		return CastChecked<EditorDataType>(GetEditorData(const_cast<NonConstAssetType*>(InAsset)));
	}

	// Forces the named variable's export public so it is reachable from another asset.
	static UE_API void EnsureVariableIsPublic(UUAFRigVMAssetEditorData* InEditorData, FName InVariableName, bool bSetupUndoRedo = true);

	// Adds a shared-asset dependency from the using asset to the source asset if one does not exist yet.
	static UE_API void EnsureSharedVariableDependency(UUAFRigVMAssetEditorData* InEditorData, const UUAFSharedVariables* InSharedVariables, bool bSetupUndoRedo = true, bool bPrintPythonCommands = false);

	// Adds a native shared variables struct to the using asset if it does not reach the struct yet.
	// A struct reached through a shared variables asset counts, so no direct entry is added for it.
	static UE_API void EnsureSharedVariableStructDependency(TNonNullPtr<UUAFRigVMAssetEditorData> InEditorData, TNonNullPtr<const UScriptStruct> InStruct, bool bSetupUndoRedo = true, bool bPrintPythonCommands = false);

	// Does not infer dependencies from bindings or modify editor data.
	static UE_API bool HasSharedVariableDependency(const UUAFRigVMAsset* InAsset, const UObject* InProvider);

	// Forces the referenced function's access to public so it is reachable from another asset.
	static UE_API void EnsureFunctionIsPublic(const FAnimNextFunctionReference& InFunction);

	// True if the referenced function still exists in its owning asset's live function library (matched by identity Guid)
	static UE_API bool DoesFunctionExistInLiveLibrary(const FAnimNextFunctionReference& InFunction);

	/**
	 * Get an AnimNext parameter type from an FEdGraphPinType.
	 * Note that the returned handle may not be valid, so should be checked using IsValid() before use.
	 **/
	static UE_API FAnimNextParamType GetParamTypeFromPinType(const FEdGraphPinType& InPinType);

	/**
	 * Get an FEdGraphPinType from an AnimNext parameter type/handle.
	 * Note that the returned pin type may not be valid.
	 **/
	static UE_API FEdGraphPinType GetPinTypeFromParamType(const FAnimNextParamType& InParamType);

	/**
	 * Get an FRigVMTemplateArgumentType from an AnimNext parameter type/handle.
	 * Note that the returned pin type may not be valid.
	 **/
	static UE_API FRigVMTemplateArgumentType GetRigVMArgTypeFromParamType(const FAnimNextParamType& InParamType);

	/** Set up a simple event graph */
	static UE_API void SetupEventGraph(URigVMController* InController, UScriptStruct* InEventStruct, FName InEventName = NAME_None, bool bPrintPythonCommand = false);

	// Gets the variables that are exported to the asset registry for an asset
	static UE_API bool GetExportedVariablesForAsset(const FAssetData& InAsset, FAnimNextAssetRegistryExports& OutExports);

	// Gets all the variables that are exported to the asset registry
	static UE_API bool GetExportedVariablesFromAssetRegistry(TMap<FAssetData, FAnimNextAssetRegistryExports>& OutExports);

	// Reads the version stamped on an asset's exported AssetRegistry data. (BeforeCustomVersionWasAdded when AR data predates versioning)
	static UE_API FUAFAssetRegistryDataVersion::Type GetAssetRegistryDataVersion(const FAssetData& InAssetData);

	// Fetches asset's exported AssetRegistry data guaranteed at/after InRequiredVersion, either from the live object (force-loaded if cached AR data is stale) or from the up-to-date AR data. Returns false in case of failure (bLoadIfStale=False and InAssetData contains data < InRequiredVersion)
	static UE_API bool GetAssetExportsAtVersion(const FAssetData& InAssetData, FUAFAssetRegistryDataVersion::Type InRequiredVersion, bool bLoadIfStale, FAnimNextAssetRegistryExports& OutExports);

	// Same as GetAssetExportsAtVersion, but keeps only exports whose data is ExportDataType.
	template<typename ExportDataType>
	static bool GetExportsOfTypeForAssetAtVersion(const FAssetData& InAssetData, FUAFAssetRegistryDataVersion::Type InRequiredVersion, bool bLoadIfStale, FAnimNextAssetRegistryExports& OutExports)
	{
		FAnimNextAssetRegistryExports AllExports;
		if (!GetAssetExportsAtVersion(InAssetData, InRequiredVersion, bLoadIfStale, AllExports))
		{
			return false;
		}

		Algo::TransformIf(AllExports.Exports, OutExports.Exports,
			[](const FAnimNextExport& Export) { return Export.Data.GetScriptStruct() == ExportDataType::StaticStruct(); },
			[](const FAnimNextExport& Export) { return Export; });
		return true;
	}

	template<typename ExportDataType>
	static bool GetExportsOfTypeForAsset(const FAssetData& InAsset, FAnimNextAssetRegistryExports& OutExports)
	{
		const int32 StartNum = OutExports.Exports.Num();
		FAnimNextAssetRegistryExports AssetExports;
		const FString TagValue = InAsset.GetTagValueRef<FString>(UE::UAF::ExportsAnimNextAssetRegistryTag);
		if (FAnimNextAssetRegistryExports::StaticStruct()->ImportText(*TagValue, &AssetExports, nullptr, PPF_None, nullptr, FAnimNextAssetRegistryExports::StaticStruct()->GetName()) != nullptr)
		{
			Algo::TransformIf(AssetExports.Exports, OutExports.Exports,
				[](const FAnimNextExport& Export)
				{
					return Export.Data.GetScriptStruct() == ExportDataType::StaticStruct();
				},
				[](const FAnimNextExport& Export)
				{
					return Export;
				});
		}

		return OutExports.Exports.Num() > StartNum;
	}

	template<typename ExportDataType>
	static bool GetExportsOfTypeFromAssetRegistry(TMap<FAssetData, FAnimNextAssetRegistryExports>& OutExports)
	{
		TArray<FAssetData> AssetData;
		{
			FARFilter Filter;
			Filter.TagsAndValues.Add(UE::UAF::ExportsAnimNextAssetRegistryTag);
			Filter.bIncludeOnlyOnDiskAssets = IsRunningCookCommandlet();
			IAssetRegistry::GetChecked().GetAssets(Filter, AssetData);
		}

		for (const FAssetData& Asset : AssetData)
		{
			const FString TagValue = Asset.GetTagValueRef<FString>(UE::UAF::ExportsAnimNextAssetRegistryTag);
			FAnimNextAssetRegistryExports AssetExports;
			if (FAnimNextAssetRegistryExports::StaticStruct()->ImportText(*TagValue, &AssetExports, nullptr, PPF_None, nullptr, FAnimNextAssetRegistryExports::StaticStruct()->GetName()) != nullptr)
			{
				FAnimNextAssetRegistryExports& Export = OutExports.Add(Asset);
				Algo::TransformIf(AssetExports.Exports, Export.Exports,
					[](const FAnimNextExport& Export)
					{
						return Export.Data.GetScriptStruct() == ExportDataType::StaticStruct();
					},
					[](const FAnimNextExport& Export)
					{
						return Export;
					});
			}
		}

		return OutExports.Num() > 0;
	}

	static void GetAssetVariableExports(const UUAFRigVMAssetEditorData* EditorData, FAnimNextAssetRegistryExports& OutExports, FAssetRegistryTagsContext Context);

	// Adds a variable declaration export for each member of a native shared variables struct, in member order.
	static UE_API void GetStructVariableExports(const UScriptStruct* Struct, TSet<FAnimNextExport>& OutExports);

	// Gets all the functions that are exported to the asset registry for the specified Tag
	static UE_API bool GetExportedFunctionsFromAssetRegistry(FName Tag, TMap<FAssetData, FRigVMGraphFunctionHeaderArray>& OutExports);

	// Resolves the full FRigVMGraphFunctionHeader for a FAnimNextFunctionReference. Reads directly from the owning asset's editor data when loaded, falls back to the asset-registry public-function exports otherwise. Returns an invalid header if no match.
	static UE_API FRigVMGraphFunctionHeader ResolveFunctionHeader(const FAnimNextFunctionReference& InReference);

	// Re-stamps a reference holding the legacy variant Guid onto the function's identity Guid; returns true if changed.
	static UE_API bool ReStampStaleFunctionReferenceGuid(FAnimNextFunctionReference& InOutReference);

	/**
	 * Remaps a reference whose target function got a new identity Guid from duplication. InPublishedHeaders holds the headers of
	 * the new identities: the asset's own function store after a plain duplicate, the batch's accumulated headers at the end of an
	 * Advanced Copy. When the Guid is not in the map, or has no header, falls back to RepairFunctionReferenceByName with
	 * InPreferredAsset (nothing happens with nullptr). Safe to run over a whole asset and to repeat.
	 */
	static UE_API bool RemapDuplicatedFunctionReferenceGuid(FAnimNextFunctionReference& InOutReference, const TMap<FGuid, FGuid>& InFunctionGuidOldToNew, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders, const UUAFRigVMAsset* InPreferredAsset = nullptr);

	/**
	 * Re-aims a reference onto the same-named function of InAsset, found in InPublishedHeaders, when its Guid names nothing there.
	 * No-op when the reference still resolves, names a different asset, or no header of InAsset carries the name.
	 */
	static UE_API bool RepairFunctionReferenceByName(FAnimNextFunctionReference& InOutReference, const UUAFRigVMAsset* InAsset, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders);

	/**
	 * Re-aims a reference whose owner is a loaded asset but whose Guid names none of that asset's functions onto the owner's
	 * same-named function. That is what a binding looks like after an Advanced Copy re-pointed its owner to the copy while the
	 * Guid still named the source function (chooser tables hold such bindings and get no duplicate-time remap). Returns true if changed.
	 */
	static UE_API bool RepairFunctionReferenceByNameOnOwner(FAnimNextFunctionReference& InOutReference);

	/** The asset's public and private function headers keyed by identity Guid, from its function store. */
	static UE_API TMap<FGuid, FRigVMGraphFunctionHeader> GetFunctionHeadersByGuid(const UUAFRigVMAssetEditorData* InEditorData);

	// Gets the exported public functions that are used by a RigVM asset
	static void GetAssetFunctions(const UUAFRigVMAssetEditorData* InEditorData, FRigVMGraphFunctionHeaderArray& OutExports);

	// Gets the non-exported private functions that are used by a RigVM asset
	static UE_API void GetAssetPrivateFunctions(const UUAFRigVMAssetEditorData* InEditorData, FRigVMGraphFunctionHeaderArray& OutExports);

	// Gets the asset-registry information needed for representing the contained data into the Workspace Outliner
	// Note: We pass parent as index to avoid the ref from being invalidated due to realloc as the export array grows recursively
	static UE_API void GetAssetWorkspaceExports(const UUAFRigVMAssetEditorData* EditorData, FWorkspaceOutlinerItemExports& OutExports, FAssetRegistryTagsContext Context);

	// Attempts to determine the type from a variable name & asset/struct path
	// If the name cannot be found, the returned type will be invalid
	// Note that this is expensive and can query the asset registry
	static UE_API FAnimNextParamType FindVariableType(const FAnimNextVariableReference& InVariableReference);
	static UE_API FAnimNextParamType FindVariableType(const FAnimNextSoftVariableReference& InSoftVariableReference);

	// Returns an user friendly name for the Function Library
	static UE_API const FText& GetFunctionLibraryDisplayName();

#if WITH_EDITOR
	static UE_API void OpenProgrammaticGraphs(UUAFRigVMAssetEditorData* InEditorData, const TArray<URigVMGraph*>& ProgrammaticGraphs);
#endif // WITH_EDITOR

	// Make a variable name that we use as a wrapper for a function param or return
	static UE_API FString MakeFunctionWrapperVariableName(FName InFunctionName, FName InVariableName);

	// Make an event name that we use as a wrapper to call RigVM functions
	static UE_API FString MakeFunctionWrapperEventName(FName InFunctionName);

	// FName form of MakeFunctionWrapperEventName.
	static UE_API FName MakeFunctionWrapperEventFName(FName InFunctionName);

	// Returns all unique variable names found within provided editor data, optionally recursing into SharedVariable entries
	static UE_API void GetVariableNames(UUAFRigVMAssetEditorData* InEditorData, TArray<FName>& OutVariableNames, bool bRecursive = true);

	// Return valid variable FName within the context of the provided EditorData (recurses into SharedVariable entries as well) 
	static UE_API FName GetValidVariableName(UUAFRigVMAssetEditorData* InEditorData, FName InBaseName);

	// Return valid variable FName within the context of the provided set of existing variable names
	static UE_API FName GetValidVariableName(FName InBaseName, const TArrayView<FName> ExistingNames);

	// Deletes the provided variable entry from its editor data, removing any references across the project its assets 
	static UE_API void DeleteVariable(UAnimNextVariableEntry* VariableEntry, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);

	/**
	 * Renames VariableEntry to NewName and updates the references to it.
	 * A public variable updates the references in all assets of the project, and other variables update the references in their own asset.
	 * Returns false and changes nothing if VariableEntry is null, NewName is None, or another entry in the same asset uses NewName.
	 */
	static UE_API bool RenameVariable(UAnimNextVariableEntry* VariableEntry, const FName NewName, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);

	// Moves the provided variable entry from its editor data to the NewOuter, replacing any references across the project its assets to reference it by its new outer asset
	static UE_API UAnimNextVariableEntry* MoveVariableToAsset(UAnimNextVariableEntry* VariableEntry, UUAFRigVMAsset* NewOuter, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);

	// Changes the provided variable entry its data type, replacing any references across the project to reference using its new data type
	static UE_API void SetVariableType(UAnimNextVariableEntry* VariableEntry, const FAnimNextParamType NewType, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);

	// Replaces the provided variable reference with ReferenceToReplaceWith within the context of InEditorData
	static UE_API void ReplaceVariableReferences(UUAFRigVMAssetEditorData* InEditorData, const FAnimNextSoftVariableReference& ReferenceToFind, const FAnimNextSoftVariableReference& ReferenceToReplaceWith, bool bForceReplace = false, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);
	
	// Replaces the provided variable reference with ReferenceToReplaceWith within the context of the project
	static UE_API void ReplaceVariableReferencesAcrossProject(const FAnimNextSoftVariableReference& ReferenceToFind, const FAnimNextSoftVariableReference& ReferenceToReplaceWith, bool bForceLoadAssets = false, bool bForceReplace = false, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);

	// Generates a deterministic GUID provided a UStruct FProperty entry
	static UE_API FGuid GenerateScriptStructPropertyGUID(const FProperty* Property);

	// Whether InEditorData already has a SharedVariables entry referencing InSharedVariables.
	static UE_API bool HasSharedVariablesReference(const UUAFRigVMAssetEditorData* InEditorData, const UUAFSharedVariables* InSharedVariables);

	// Returns whether or not it is valid to add InSharedVariables to InEditorData, and if not OutErrorMessage will contain the reasoning
	static UE_API bool CanAddSharedVariablesReference(UUAFRigVMAssetEditorData* InEditorData, const UUAFSharedVariables* InSharedVariables, FString* OutErrorMessage = nullptr);

	// Rewrites the reference described by InSite to InNewRef. Special handling of URigVMVariableNode stored BindableValues (rest finds property along InSite its path)
	static UE_API void SetVariableReference(UUAFRigVMAssetEditorData* InEditorData, const FUAFVariableReferenceSite& InSite, const FAnimNextVariableReference& InNewRef, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);

	// Removes a SharedVariable reference from the provided EditorData, and ensures that any references to variables within the SharedVariables are replaced
	static UE_API bool RemoveSharedVariablesReference(UUAFRigVMAssetEditorData* EditorData, const FSoftObjectPath& SharedVariablesPath);
	
	// Generate a (function) workspace export for the provided URigVMLibraryNode
	static UE_API FWorkspaceOutlinerItemExport MakeFunctionExport(const URigVMLibraryNode* FunctionNode, const FWorkspaceOutlinerItemExport& ParentExport);
	
	// Generate a (collapse graph) workspace export for the provided URigVMCollapseNode
	static UE_API FWorkspaceOutlinerItemExport MakeCollapsedGraphExport(const URigVMCollapseNode* CollapseNode, const FWorkspaceOutlinerItemExport& ParentExport);

	// Generate a (asset reference) workspace export for the provided asset path
	static UE_API FWorkspaceOutlinerItemExport MakeAssetReferenceExport(const FSoftObjectPath& ReferencedAssetPath, const FWorkspaceOutlinerItemExport& ParentExport, bool bShouldExpand = true);

	// Appends every asset a struct's property hierarchy points at, recursing through nested structs, instanced structs
	static UE_API void GetStructAssetReferences(const UScriptStruct* InStruct, const void* InStructMemory, TArray<FSoftObjectPath>& OutAssetPaths);

	// Builds the external variable set from live editor data. bIncludeInputScope=false keeps the set
	// aligned 1:1 with the compiled (Input-excluding) property bags.
	static UE_API void GetExternalVariables(const UUAFRigVMAssetEditorData* EditorData, TArray<FRigVMExternalVariable>& OutVariables, bool bIncludeInputScope = false);

	/** Parse a FAnimNextVariableReference from a pin's default value. Returns the parsed reference (may be None/invalid). */
	static UE_API FAnimNextVariableReference ParseVariableReferenceFromPin(const UEdGraphPin* InPin);

	// Moves a legacy FAnimNextVariableReference value from its orphaned pin onto the retyped
	// live pin. Call from ReconstructNode. Returns true when a value moved.
	static UE_API bool TryUpgradeLegacyVariableReferencePin(UEdGraphNode* InNode, FName InVariablePinName);

	/** Whether the pin, or any sub-pin it was split into, has a link. A split struct pin carries its links on its children. */
	static UE_API bool IsPinLinkedIncludingSubPins(const UEdGraphPin* InPin);

	/**
	 * Set a pin's type, recombining it first if it was split: the split children describe the old type and would otherwise
	 * survive the change with their links. Existing links on the pin are broken, as a type change invalidates them.
	 */
	static UE_API void SetPinTypeRecombiningSplitPins(UEdGraphPin* InPin, const FEdGraphPinType& InNewType);

	/**
	 * True unless the reference resolves to a non-Input variable. Unloaded or unresolvable
	 * references count as Input.
	 */
	static UE_API bool IsInputScopeVariable(const FAnimNextVariableReference& InReference);

	/** True unless the reference resolves to a non-Output variable. */
	static UE_API bool IsOutputScopeVariable(const FAnimNextVariableReference& InReference);

	/** Preload assets referenced by a variable reference pin. Call from PreloadRequiredAssets. */
	static UE_API void PreloadVariableReferenceAssets(const UEdGraphPin* InVariablePin);
	
	/** Attempt to find the EdGraph Node which corresponds to the provided ModelNode */

	/** Finds the editor node representing a model node. Null for a node with no editor counterpart of its own (e.g. an injected node). */
	static UE_API URigVMEdGraphNode* FindEdNodeForModelNode(const URigVMNode* InModelNode);

private:
	static void SetNodeVariableReference(UUAFRigVMAssetEditorData* InEditorData, URigVMVariableNode* InNode, const FAnimNextVariableReference& InNewRef, bool bSetupUndoRedo = true, bool bPrintPythonCommands = true);

	static void GetInternalVariables(const UUAFRigVMAssetEditorData* EditorData, TArray<FRigVMExternalVariable>& OutVariables, bool bIncludeInputScope);

	static UE_API void CompileVariableBindingsInternal(const FRigVMCompileSettings& InSettings, UUAFRigVMAsset* InAsset, TArray<URigVMGraph*>& OutGraphs, bool bInThreadSafe);
	
	static void GetSubGraphWorkspaceExportsRecursive(const UUAFRigVMAssetEditorData* EditorData, FWorkspaceOutlinerItemExports& OutExports, const FWorkspaceOutlinerItemExport& RootExport, int32 ParentExportIndex, URigVMEdGraph* RigVMEdGraph, FAssetRegistryTagsContext Context);

	// Gets the exported variables that are used by a RigVM asset	
	static void GetAssetVariableExports(const UUAFRigVMAssetEditorData* EditorData, TSet<FAnimNextExport>& OutExports, FAssetRegistryTagsContext Context, EAnimNextExportedVariableFlags InFlags = EAnimNextExportedVariableFlags::NoFlags);

	static void ProcessPinAssetReferences(const URigVMPin* InPin, FWorkspaceOutlinerItemExports& OutExports, const FWorkspaceOutlinerItemExport& RootExport, int32 ParentExportIndex);
	static void RetrieveReferencedSharedVariableSources(const UUAFRigVMAsset* InAsset, TSet<const UUAFRigVMAsset*>& ReferencedVariableAssets, TSet<const UScriptStruct*>& ReferencedVariableStructs, TSet<TScriptInterface<const IRigVMRuntimeAssetInterface>>& ReferencedVariableRigVMAssets);
};

}

#undef UE_API
