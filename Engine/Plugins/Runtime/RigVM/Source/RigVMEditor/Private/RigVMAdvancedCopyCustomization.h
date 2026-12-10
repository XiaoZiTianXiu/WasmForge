// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AdvancedCopyCustomization.h"
#include "IAssetTools.h"
#include "UObject/SoftObjectPath.h"
#include "RigVMModel/RigVMClient.h"   // RigVMPathUtils::FPathReplacement

#include "RigVMAdvancedCopyCustomization.generated.h"

class URigVMRuntimeAsset;
class IRigVMClientHost;
struct FRigVMGraphVariableDescription;

/**
 * Advanced Copy customization for RigVM-shaped assets (URigVMRuntimeAsset, URigVMBlueprint,
 * URigVMEditorAsset and their subclasses).
 *
 * Drives a post-copy remap pass that delegates to IRigVMClientHost::OnAdvancedCopyComplete on each copied asset.
 * The pass is bound to the AssetTools completion event (see FRigVMEditorModule), not to the copy params, so it also
 * runs for folder copies. Putting the remap on IRigVMClientHost lets layered systems (e.g. UAF asset hosts) override
 * and add asset-specific behavior without subclassing this customization.
 */
UCLASS()
class URigVMAdvancedCopyCustomization : public UAdvancedCopyCustomization
{
	GENERATED_BODY()

public:
	URigVMAdvancedCopyCustomization(const FObjectInitializer& ObjectInitializer);

	//~ Begin UAdvancedCopyCustomization
	virtual void EditCopyParams(FAdvancedCopyParams& CopyParams) const override;
	//~ End UAdvancedCopyCustomization

	/** Post-copy remap, replaces various type strings and guids only after all copied assets have finalized. */
	void HandleAdvancedCopyComplete(bool bSuccess, const TArray<FAssetRenameData>& AllCopiedAssets);

	/** Bound to IAssetTools' Begin event: opens the batch for the process-wide duplicate maps. */
	void HandleAdvancedCopyBegin();

private:
	/** Package and folder names the user selected for the current batch, captured in EditCopyParams. */
	TArray<FString> BatchSelectedPackagesOrFolders;

	/** RigVM.ValidateBytecode as it was when HandleAdvancedCopyBegin turned it off; unset while validation is untouched. */
	TOptional<int32> BytecodeValidationToRestore;

	/** Restores RigVM.ValidateBytecode, once, if HandleAdvancedCopyBegin turned it off. */
	void RestoreBytecodeValidation();

	/** Everything the phases of HandleAdvancedCopyComplete share for one copy; defined in the .cpp. */
	struct FPostCopyRemapState;

	/** Redirect map, destination set, loaded object map and the top-level asset per copied package. False when nothing needs remapping. */
	bool BeginBatch(const TArray<FAssetRenameData>& AllCopiedAssets, FPostCopyRemapState& State) const;

	/** Selected packages plus packages that reference anything else in the batch; nothing else can name a copied asset. */
	void GatherAssetsInRemapScope(FPostCopyRemapState& State) const;

	/** Every host of the copied asset re-points its own cross-asset references. True when the asset must re-save. */
	bool RedirectHostReferencesForAsset(const FSoftObjectPath& AssetPath, FPostCopyRemapState& State) const;

	/** Loads the copy; null for a row that resolves into a source package, which must not be remapped or saved. */
	UObject* LoadCopiedObject(const FSoftObjectPath& AssetPath, const FPostCopyRemapState& State) const;

	/** Path pairs longest-first plus user-defined enum/struct type tokens, and the source mount roots used as a cheap reject test. */
	void BuildBatchReplacementTable(FPostCopyRemapState& State) const;

	/** Every object of every copied package: the asset, its generated class and CDO, and their subobjects. */
	void GatherCopiedPackageObjects(FPostCopyRemapState& State) const;

	/** The pin, leftover-reference, string-path and property-bag passes over each gathered object. */
	void ApplyBatchReplacements(FPostCopyRemapState& State) const;

	/** Rebuilds every host's function store, repairs reference headers, drops stale compilation data, recompiles callee-first. */
	void RebuildAndRecompileHosts(FPostCopyRemapState& State) const;

	/** Recompiles the plain Blueprints this remap touched, then saves every package it modified, under scoped redirects. */
	void RecompileAndSaveRemapModifiedPackages(FPostCopyRemapState& State) const;

public:

	/**
	 * Build a soft-object-path redirect map from the engine's per-asset rename data.
	 * Public so tests can exercise the mapping independently of an actual copy run.
	 */
	static TMap<FSoftObjectPath, FSoftObjectPath> BuildRedirectMap(const TArray<FAssetRenameData>& AllCopiedAssets);

	/**
	 * True when any copied asset is a RigVM host (runtime asset, URigVMHost or legacy Blueprint host), judged from the registry
	 * record of its source without loading. The post-copy remap only runs for such a batch. Public for the content-free tests.
	 */
	static bool BatchContainsRigVMHost(const TArray<FAssetRenameData>& AllCopiedAssets);

	/**
	 * Locate the IRigVMClientHost that owns the cross-asset references inside a freshly-copied package.
	 * Returns nullptr if the loaded object isn't a RigVM-shaped asset.
	 */
	static IRigVMClientHost* FindClientHostForCopiedAsset(const FSoftObjectPath& NewObjectPath);

	/**
	 * Gather every IRigVMClientHost owned by a freshly-copied asset, outermost first: the asset, then its direct children.
	 * An asset can own more than one - a UAF asset with an embedded StateTree keeps a second host on the
	 * StateTree's editor data, with its own graphs and function store.
	 */
	static void FindAllClientHostsForCopiedAsset(const FSoftObjectPath& NewObjectPath, TArray<IRigVMClientHost*>& OutHosts);

	/**
	 * Repoints a copied asset's property bags at the copied user-defined types.
	 * Bag structs are shared globally out of the transient package and keyed by a hash of their property
	 * descriptors, so they sit outside the set Advanced Copy replaces references within without this.
	 */
	static int32 RetargetPropertyBagTypes(UObject* InCopiedObject, const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects);

	/** Resolves the redirect map to loaded objects once per copy; resolving it per asset is millions of lookups. */
	/**
	 * Re-aims hard references inside a copied object that still point at the source, through the loaded source-to-copy map.
	 * Needed after any pass that regenerates derived data (a recompile re-resolves against whatever is mounted).
	 */
	static int32 RedirectLeftoverSourceObjectReferences(UObject* InCopiedObject, const TMap<UObject*, UObject*>& SourceToCopy);

	static void BuildLoadedRedirectObjectMap(const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects, TMap<UObject*, UObject*>& OutSourceToCopy);

	/**
	 * Rewrites relocated paths held as soft object paths or as FString content, across a
	 * copied asset and its subobjects. Existing fixup paths have no knowledge of RigVM type string storage.
	 */
	static int32 RemapSourcePathsInProperties(UObject* InCopiedObject, const TArray<RigVMPathUtils::FPathReplacement>& InSortedReplacements, const TArray<FString>& InSourceRoots);

	/**
	 * Re-aims graph pin data across a copied asset and its subobjects: hard DefaultObject pointers, weak
	 * PinType.PinSubCategoryObject type bindings, and path-bearing default value strings.
	 */
	static int32 RemapGraphPinReferences(UObject* InCopiedObject, const TMap<UObject*, UObject*>& SourceToCopy, const TArray<RigVMPathUtils::FPathReplacement>& InSortedReplacements, const TArray<FString>& InSourceRoots);

	/**
	 * Retypes one variable description whose user-defined enum/struct moved with the copy,
	 * rewriting its CPPType string and CPPTypeObjectPath to name the copied type. Returns true if changed.
	 * Public so tests can exercise it independently of an actual copy run.
	 */
	static bool RemapVariableDescription(FRigVMGraphVariableDescription& InOutDesc, const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects);

	/**
	 * Walk every member variable on the asset at CopiedAssetPath; for any whose CPPTypeObjectPath
	 * appears as a key in Redirects, retype the variable against the redirected target object via
	 * IRigVMEditorAssetInterface::ChangeMemberVariableType. Triggers a recompile of the asset.
	 */
	static void RemapVariableTypesPostCopy(const FSoftObjectPath& CopiedAssetPath, const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects);
};
