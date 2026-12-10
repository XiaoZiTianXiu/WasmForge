// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMAdvancedCopyCustomization.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "FileHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Misc/RedirectCollector.h"
#include "Misc/PackageName.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "Engine/UserDefinedEnum.h"
#include "BlueprintCompilationManager.h"
#include "StructUtils/PropertyBag.h"
#include "StructUtils/UserDefinedStruct.h"
#include "RigVMBlueprintLegacy.h"
#include "RigVMCore/RigVMVariableDescription.h"
#include "RigVMEditorAsset.h"
#include "RigVMCore/RigVMGraphFunctionIdentifier.h"
#include "RigVMCore/RigVMRegistry.h"
#include "RigVMCore/RigVM.h"
#include "RigVMDeveloperModule.h"
#include "RigVMHost.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/InstancedStructContainer.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMRuntimeAsset.h"
#include "RigVMTypeUtils.h"
#include "UObject/Package.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMAdvancedCopyCustomization)

#define LOCTEXT_NAMESPACE "RigVMAdvancedCopyCustomization"

namespace UE::RigVM::AdvancedCopy::Private
{
	/** The whole post-copy remap; off leaves an Advanced Copy exactly as the engine made it. */
	bool bPostCopyRemapEnabled = true;
	FAutoConsoleVariableRef CVarPostCopyRemapEnabled(
		TEXT("RigVM.AdvancedCopyPostCopyRemap"),
		bPostCopyRemapEnabled,
		TEXT("Run the RigVM post-copy remap after an Advanced Copy whose batch contains a RigVM host."),
		ECVF_Default
	);
}

namespace
{

// True when any element of the visited path is a map key or a set element: those values are part of their container's hash, so
// rewriting one in place leaves the index stale (undefined lookups). Covers a path nested inside a struct that is itself a key.
bool IsInsideContainerKey(const FPropertyVisitorPath& InPath)
{
	for (const FPropertyVisitorInfo& Info : InPath.GetPath())
	{
		if (Info.PropertyInfo == EPropertyVisitorInfoType::MapKey)
		{
			return true;
		}
		if (Info.PropertyInfo == EPropertyVisitorInfoType::ContainerIndex && Info.Property != nullptr && Info.Property->GetOwner<FSetProperty>() != nullptr)
		{
			return true;
		}
	}
	return false;
}

// UStruct::Visit over every value beneath InStruct/InMemory. The engine visitor already enters FInstancedStruct payloads and so the
// values of a property bag; FInstancedStructContainer (StateTree and chooser data) has no visitor of its own, so its elements are
// entered here. A value is visited before its contents, so a visitor that retypes a property bag is descended into after the migration.
void VisitPropertyValues(const UStruct* InStruct, void* InMemory, FPropertyVisitorPath& InPath, const TFunctionRef<void(const FPropertyVisitorContext&)>& InVisitor)
{
	FPropertyVisitorContext Context(InPath, FPropertyVisitorData(InMemory, nullptr));
	InStruct->Visit(Context, [&InVisitor](const FPropertyVisitorContext& InContext) -> EPropertyVisitorControlFlow
	{
		InVisitor(InContext);

		// Stepping into an object property visits the referenced object's class, following references out of the copied object
		// (and around cycles); the callers walk each copied object and its subobjects themselves.
		const FProperty* Property = InContext.Path.Top().Property;
		if (CastField<FObjectPropertyBase>(Property) != nullptr)
		{
			return EPropertyVisitorControlFlow::StepOver;
		}

		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		if (StructProperty == nullptr || StructProperty->Struct != FInstancedStructContainer::StaticStruct())
		{
			return EPropertyVisitorControlFlow::StepInto;
		}

		FInstancedStructContainer* Container = static_cast<FInstancedStructContainer*>(InContext.Data.PropertyData);
		for (int32 Index = 0; Index < Container->Num(); ++Index)
		{
			FStructView View = (*Container)[Index];
			if (View.IsValid())
			{
				FPropertyVisitorScope ElementScope(InContext.Path, FPropertyVisitorInfo(StructProperty, Index, EPropertyVisitorInfoType::ContainerIndex));
				VisitPropertyValues(View.GetScriptStruct(), View.GetMemory(), InContext.Path, InVisitor);
			}
		}
		return EPropertyVisitorControlFlow::StepOver;
	});
}

void VisitPropertyValues(UObject* InObject, const TFunctionRef<void(const FPropertyVisitorContext&)>& InVisitor)
{
	FPropertyVisitorPath Path;
	VisitPropertyValues(InObject->GetClass(), InObject, Path, InVisitor);
}

} // namespace

URigVMAdvancedCopyCustomization::URigVMAdvancedCopyCustomization(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bShouldGenerateRelativePaths = true;
}

void URigVMAdvancedCopyCustomization::EditCopyParams(FAdvancedCopyParams& CopyParams) const
{
	// The engine only ever uses the CDO for a customization and the completion pass runs on it too, so batch state lives here.
	URigVMAdvancedCopyCustomization* MutableThis = const_cast<URigVMAdvancedCopyCustomization*>(this);

	// What the user SELECTED (dependency expansion is treated differently later); idempotent across the engine's per-package calls.
	MutableThis->BatchSelectedPackagesOrFolders.Reset();
	for (const FName& Selected : CopyParams.GetSelectedPackageOrFolderNames())
	{
		MutableThis->BatchSelectedPackagesOrFolders.Add(Selected.ToString());
	}
}

void URigVMAdvancedCopyCustomization::HandleAdvancedCopyBegin()
{
	// Every duplicate appends to the process-wide maps, so a copy starts from an empty set. This runs for every copy, which
	// EditCopyParams does not: a folder selection resolves to the default customization.
	FRigVMClient::ResetAccumulatedDuplicateFunctionGuidRemap();

	// Until the batch-final recompile, compiles run against a half-remapped batch: a duplicate's pins already name the copied
	// user-defined types while the assets it reads variables from may still name the source ones. Those programs are never run;
	// validation would only reset them with an error. RigVM.ValidateBytecode is the switch for both validation passes and is
	// restored for the batch-final recompile. A value set from the console outranks a code set and stays, with a warning.
	if (!BytecodeValidationToRestore.IsSet())
	{
		if (IConsoleVariable* ValidateBytecode = IConsoleManager::Get().FindConsoleVariable(TEXT("RigVM.ValidateBytecode")))
		{
			BytecodeValidationToRestore = ValidateBytecode->GetInt();
			if (*BytecodeValidationToRestore != 0)
			{
				const int32 Off = 0;
				ValidateBytecode->Set(Off, ECVF_SetByCode);
			}
		}
	}
}

void URigVMAdvancedCopyCustomization::RestoreBytecodeValidation()
{
	if (BytecodeValidationToRestore.IsSet())
	{
		IConsoleVariable* ValidateBytecode = IConsoleManager::Get().FindConsoleVariable(TEXT("RigVM.ValidateBytecode"));
		if (ValidateBytecode != nullptr && *BytecodeValidationToRestore != 0)
		{
			const int32 Previous = *BytecodeValidationToRestore;
			ValidateBytecode->Set(Previous, ECVF_SetByCode);
		}
		BytecodeValidationToRestore.Reset();
	}
}

struct URigVMAdvancedCopyCustomization::FPostCopyRemapState
{
	// Top-level asset of one copied package, old and new path.
	struct FCopiedAssetPaths
	{
		FSoftObjectPath NewPath;
		FSoftObjectPath OldPath;
	};

	TMap<FSoftObjectPath, FSoftObjectPath> Redirects;

	// Only packages the copy CREATED may enter the batch save; anything else is a leaked source object and would write SOURCE content.
	TSet<FName> DestinationPackageNames;
	TSet<UPackage*> ModifiedPackages;

	// Rename rows are per OBJECT (>150k for a large closure); collapsed to one top-level path per package.
	TMap<FName, FCopiedAssetPaths> PackageToAssetPath;

	// The subset of PackageToAssetPath the per-asset passes run on - see GatherAssetsInRemapScope.
	TArray<FCopiedAssetPaths> AssetsInRemapScope;

	// Hosts per copied asset, found once; the per-asset and the rebuild phases both read from here.
	TMap<FSoftObjectPath, TArray<IRigVMClientHost*>> HostsByAsset;
	// Hosts whose auto VM recompile is held for the batch; released after the explicit batch recompile.
	TArray<IRigVMClientHost*> BracketedHosts;

	const TArray<IRigVMClientHost*>& GetHosts(const FSoftObjectPath& AssetPath)
	{
		if (const TArray<IRigVMClientHost*>* Found = HostsByAsset.Find(AssetPath))
		{
			return *Found;
		}
		TArray<IRigVMClientHost*>& Hosts = HostsByAsset.Add(AssetPath);
		URigVMAdvancedCopyCustomization::FindAllClientHostsForCopiedAsset(AssetPath, Hosts);
		return Hosts;
	}

	// Resolved once for the whole copy - see BuildLoadedRedirectObjectMap.
	TMap<UObject*, UObject*> LoadedSourceToCopy;
	TArray<UObject*> CopiedObjects;

	// Batch-wide replacement table (paths and user-defined type tokens) and the mount roots used as a cheap reject test.
	TArray<RigVMPathUtils::FPathReplacement> SortedReplacements;
	TArray<FString> SourceRoots;

	// Every object of every copied package (asset, generated class, CDO, subobjects): what the batch passes run on.
	TArray<UObject*> PackageRootObjects;

	void MarkPackageModified(UPackage* Package)
	{
		if (Package == nullptr || ModifiedPackages.Contains(Package))
		{
			return;
		}
		if (!DestinationPackageNames.Contains(Package->GetFName()))
		{
			UE_LOGF(LogRigVMDeveloper, Warning,
				"AdvancedCopy: refused to schedule non-destination package '%ls' for the batch save.",
				*Package->GetName());
			return;
		}
		Package->MarkPackageDirty();
		ModifiedPackages.Add(Package);
	}
};

void URigVMAdvancedCopyCustomization::HandleAdvancedCopyComplete(bool bSuccess, const TArray<FAssetRenameData>& AllCopiedAssets)
{
	// Every exit path: close the batch so a later duplication outside this copy cannot be re-aimed by its pairs.
	ON_SCOPE_EXIT
	{
		RestoreBytecodeValidation();
		FRigVMClient::ResetAccumulatedDuplicateFunctionGuidRemap();
		BatchSelectedPackagesOrFolders.Reset();
	};

	if (!bSuccess || AllCopiedAssets.Num() == 0 || !UE::RigVM::AdvancedCopy::Private::bPostCopyRemapEnabled)
	{
		return;
	}

	FPostCopyRemapState State;
	if (!BeginBatch(AllCopiedAssets, State))
	{
		return;
	}

	GatherAssetsInRemapScope(State);

	// Load every copy and hold every host's auto recompile before the first remap. A retyped shared-variables asset recompiles the
	// hosts that consume it, and a compile against a half-remapped batch mixes source and copied types: the VM refuses that bytecode
	// with an error instead of running it. The explicit batch recompile below compiles everything once, consistently.
	for (const FPostCopyRemapState::FCopiedAssetPaths& Paths : State.AssetsInRemapScope)
	{
		if (LoadCopiedObject(Paths.NewPath, State) == nullptr)
		{
			continue;
		}
		for (IRigVMClientHost* Host : State.GetHosts(Paths.NewPath))
		{
			if (!State.BracketedHosts.Contains(Host))
			{
				State.BracketedHosts.Add(Host);
				Host->IncrementVMRecompileBracket();
			}
		}
	}

	// Per asset, in this order: its hosts redirect their own references, its variables are retyped, then it enters the batch scope.
	for (const FPostCopyRemapState::FCopiedAssetPaths& Paths : State.AssetsInRemapScope)
	{
		// Load and validate first: a row that resolves into a source package must not be remapped at all.
		UObject* CopiedObject = LoadCopiedObject(Paths.NewPath, State);
		if (CopiedObject == nullptr)
		{
			continue;
		}

		const bool bAssetChanged = RedirectHostReferencesForAsset(Paths.NewPath, State);
		RemapVariableTypesPostCopy(Paths.NewPath, State.Redirects);

		State.CopiedObjects.AddUnique(CopiedObject);
		if (bAssetChanged)
		{
			State.MarkPackageModified(CopiedObject->GetPackage());
		}
	}

	// Then over every object of every copied package, with the batch-wide replacement table.
	BuildBatchReplacementTable(State);
	GatherCopiedPackageObjects(State);
	ApplyBatchReplacements(State);

	// Every remap is in: what the batch recompile produces must validate.
	RestoreBytecodeValidation();
	RebuildAndRecompileHosts(State);

	// The explicit recompiles are done; closing a bracket recompiles only a host the batch still left dirty.
	for (IRigVMClientHost* Host : State.BracketedHosts)
	{
		Host->DecrementVMRecompileBracket();
	}
	State.BracketedHosts.Reset();

	RecompileAndSaveRemapModifiedPackages(State);
}

bool URigVMAdvancedCopyCustomization::BeginBatch(const TArray<FAssetRenameData>& AllCopiedAssets, FPostCopyRemapState& State) const
{
	// RigVM's business only. A batch with no RigVM host in it (a folder of materials, another plugin's copy flow) is left exactly as
	// the engine made it.
	if (!BatchContainsRigVMHost(AllCopiedAssets))
	{
		UE_LOGF(LogRigVMDeveloper, Verbose, "AdvancedCopy: no RigVM host among %d copied assets - post-copy remap skipped.", AllCopiedAssets.Num());
		return false;
	}

	State.Redirects = BuildRedirectMap(AllCopiedAssets);
	if (State.Redirects.Num() == 0)
	{
		return false;
	}

	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects = State.Redirects;
	TSet<FName>& DestinationPackageNames = State.DestinationPackageNames;
	TMap<FName, FPostCopyRemapState::FCopiedAssetPaths>& PackageToAssetPath = State.PackageToAssetPath;

	DestinationPackageNames.Reserve(Redirects.Num());
	for (const TPair<FSoftObjectPath, FSoftObjectPath>& Redirect : Redirects)
	{
		DestinationPackageNames.Add(Redirect.Value.GetLongPackageFName());
	}

	for (const FAssetRenameData& Rename : AllCopiedAssets)
	{
		if (Rename.NewObjectPath.IsNull() || !Rename.NewObjectPath.GetSubPathString().IsEmpty())
		{
			continue;
		}

		// A row that does not point at a copy must not enter the remap: it would dirty and save the SOURCE asset.
		if (Rename.NewObjectPath == Rename.OldObjectPath)
		{
			UE_LOGF(LogRigVMDeveloper, Warning,
				"AdvancedCopy: rename entry maps '%ls' onto itself - skipped (no copy to remap).",
				*Rename.OldObjectPath.ToString());
			continue;
		}

		PackageToAssetPath.FindOrAdd(Rename.NewObjectPath.GetLongPackageFName()) = { Rename.NewObjectPath, Rename.OldObjectPath };
	}

	return PackageToAssetPath.Num() > 0;
}

void URigVMAdvancedCopyCustomization::GatherAssetsInRemapScope(FPostCopyRemapState& State) const
{
	const TMap<FName, FPostCopyRemapState::FCopiedAssetPaths>& PackageToAssetPath = State.PackageToAssetPath;

	// Work avoidance, never by asset type: a package is processed if it was selected or references anything else in the batch.
	// Loading is ~1s per not-in-memory package and most of an external closure is content no pass can change.
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	TSet<FName> CopiedSourcePackages;
	CopiedSourcePackages.Reserve(PackageToAssetPath.Num());
	for (const TPair<FName, FPostCopyRemapState::FCopiedAssetPaths>& PackageAndAsset : PackageToAssetPath)
	{
		CopiedSourcePackages.Add(PackageAndAsset.Value.OldPath.GetLongPackageFName());
	}

	auto NeedsPostCopyPasses = [this, &AssetRegistry, &CopiedSourcePackages](const FPostCopyRemapState::FCopiedAssetPaths& Paths) -> bool
	{
		// Folder copy: nothing recorded the selection (default customization only), so everything copied is in scope.
		if (BatchSelectedPackagesOrFolders.IsEmpty())
		{
			return true;
		}

		const FName SourcePackage = Paths.OldPath.GetLongPackageFName();

		// Selected packages always run: a package never lists itself as a dependency, yet a rig's subobjects reference each other by path.
		const FString SourcePackageString = SourcePackage.ToString();
		for (const FString& SelectedRoot : BatchSelectedPackagesOrFolders)
		{
			// An empty entry would prefix-match everything and quietly turn the gate off for the batch.
			if (SelectedRoot.IsEmpty())
			{
				continue;
			}

			// A selected entry can be a FOLDER; anchor on the path boundary so "/Game/Rig" cannot claim "/Game/RigOther".
			if (SourcePackageString.StartsWith(SelectedRoot)
				&& (SourcePackageString.Len() == SelectedRoot.Len()
					|| SourcePackageString[SelectedRoot.Len()] == TEXT('/')
					|| SelectedRoot.EndsWith(TEXT("/"))))
			{
				return true;
			}
		}

		TArray<FName> Dependencies;
		AssetRegistry.GetDependencies(SourcePackage, Dependencies);
		for (const FName& Dependency : Dependencies)
		{
			if (CopiedSourcePackages.Contains(Dependency))
			{
				return true;
			}
		}

		// Not selected and no batch-internal dependency: nothing here can name a copied asset.
		return false;
	};

	for (const TPair<FName, FPostCopyRemapState::FCopiedAssetPaths>& PackageAndAsset : PackageToAssetPath)
	{
		if (NeedsPostCopyPasses(PackageAndAsset.Value))
		{
			State.AssetsInRemapScope.Add(PackageAndAsset.Value);
		}
	}
}

bool URigVMAdvancedCopyCustomization::RedirectHostReferencesForAsset(const FSoftObjectPath& AssetPath, FPostCopyRemapState& State) const
{
	const TArray<IRigVMClientHost*>& Hosts = State.GetHosts(AssetPath);

	bool bChanged = false;
	for (IRigVMClientHost* Host : Hosts)
	{
		bChanged |= Host->OnAdvancedCopyComplete(State.Redirects);
	}

	// RigVM-hosted assets always re-save (derived data regenerates); plain content only if a batch pass changed it.
	return bChanged || Hosts.Num() > 0;
}

UObject* URigVMAdvancedCopyCustomization::LoadCopiedObject(const FSoftObjectPath& AssetPath, const FPostCopyRemapState& State) const
{
	UObject* CopiedObject = AssetPath.TryLoad();
	if (CopiedObject == nullptr)
	{
		return nullptr;
	}

	// A half-duplicated row loads an object still OUTERED TO THE SOURCE; keep it out of the batch scope.
	UPackage* CopiedPackage = CopiedObject->GetPackage();
	if (CopiedPackage == nullptr || !State.DestinationPackageNames.Contains(CopiedPackage->GetFName()))
	{
		UE_LOGF(LogRigVMDeveloper, Warning,
			"AdvancedCopy: copy path '%ls' resolved to an object in non-destination package '%ls' - excluded from the batch.",
			*AssetPath.ToString(), CopiedPackage ? *CopiedPackage->GetName() : TEXT("<null>"));
		return nullptr;
	}

	return CopiedObject;
}

void URigVMAdvancedCopyCustomization::BuildBatchReplacementTable(FPostCopyRemapState& State) const
{
	// Resolve the redirects to objects only now: the per-asset steps loaded the copies, and a header-patched copy is not in
	// memory before that.
	BuildLoadedRedirectObjectMap(State.Redirects, State.LoadedSourceToCopy);

	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects = State.Redirects;
	const TMap<UObject*, UObject*>& LoadedSourceToCopy = State.LoadedSourceToCopy;
	TArray<RigVMPathUtils::FPathReplacement>& SortedReplacements = State.SortedReplacements;
	TArray<FString>& SourceRoots = State.SourceRoots;

	// After the whole batch, not per asset: each per-asset recompile re-caches whatever resolves, which is the source while it is
	// mounted. Longest first so a path that is a prefix of another cannot rewrite it out from under the longer match.
	RigVMPathUtils::BuildPathReplacements(Redirects, SortedReplacements);

	// The handful of distinct mount roots the copy relocates from, used as a cheap reject test.
	for (const RigVMPathUtils::FPathReplacement& Replacement : SortedReplacements)
	{
		const int32 SecondSlash = Replacement.Key.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
		if (SecondSlash != INDEX_NONE)
		{
			SourceRoots.AddUnique(Replacement.Key.Left(SecondSlash + 1));
		}
	}

	// User-defined enum tokens embed a hash of the asset path ("EUserDefinedEnum_<Name>_<hash>"), so a copied pin keeping the source
	// token still names the SOURCE type by registry lookup; rewrite tokens like relocated paths (they also join the pre-filter probes).
	for (const TPair<UObject*, UObject*>& Pair : LoadedSourceToCopy)
	{
		if (Pair.Key->IsA<UEnum>() || Pair.Key->IsA<UScriptStruct>())
		{
			const FString OldToken = RigVMTypeUtils::CPPTypeFromObject(Pair.Key);
			const FString NewToken = RigVMTypeUtils::CPPTypeFromObject(Pair.Value);
			if (!OldToken.IsEmpty() && !NewToken.IsEmpty() && OldToken != NewToken)
			{
				RigVMPathUtils::FPathReplacement& TokenPair = SortedReplacements.AddDefaulted_GetRef();
				TokenPair.Key = OldToken;
				TokenPair.Value = NewToken;
				TokenPair.PrefixLen = NewToken.Len() - OldToken.Len();
				TokenPair.bSuffixPreserving = TokenPair.PrefixLen > 0 && NewToken.EndsWith(OldToken, ESearchCase::CaseSensitive);
				SourceRoots.AddUnique(OldToken);
			}
		}
	}

	// Re-sort after appending the token pairs: longest key first (see BuildPathReplacements).
	SortedReplacements.Sort([](const RigVMPathUtils::FPathReplacement& A, const RigVMPathUtils::FPathReplacement& B)
	{
		return A.Key.Len() > B.Key.Len();
	});
}

void URigVMAdvancedCopyCustomization::GatherCopiedPackageObjects(FPostCopyRemapState& State) const
{
	// Every object in each copied package, not just the asset: a Blueprint's generated class and CDO sit beside the asset in
	// the package, and that is where the copy-time compile left source references.
	TSet<UPackage*> CopiedPackages;
	for (UObject* CopiedObject : State.CopiedObjects)
	{
		CopiedPackages.Add(CopiedObject->GetPackage());
	}

	TArray<UObject*>& PackageRootObjects = State.PackageRootObjects;
	for (UPackage* Package : CopiedPackages)
	{
		ForEachObjectWithPackage(Package, [&PackageRootObjects](UObject* Object)
		{
			PackageRootObjects.Add(Object);
			return true;
		}, EGetObjectsFlags::None);
	}
}

void URigVMAdvancedCopyCustomization::ApplyBatchReplacements(FPostCopyRemapState& State) const
{
	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects = State.Redirects;
	const TMap<UObject*, UObject*>& LoadedSourceToCopy = State.LoadedSourceToCopy;
	const TArray<RigVMPathUtils::FPathReplacement>& SortedReplacements = State.SortedReplacements;
	const TArray<FString>& SourceRoots = State.SourceRoots;
	const TArray<UObject*>& PackageRootObjects = State.PackageRootObjects;

	for (UObject* RootObject : PackageRootObjects)
	{
		// Pins first: the archive below fixes compiled bytecode, the pins are what a later recompile regenerates it from.
		const int32 NumPinsForRoot = RemapGraphPinReferences(RootObject, LoadedSourceToCopy, SortedReplacements, SourceRoots);
		const int32 NumReferencesForRoot = RedirectLeftoverSourceObjectReferences(RootObject, LoadedSourceToCopy);
		const int32 NumPathsForRoot = RemapSourcePathsInProperties(RootObject, SortedReplacements, SourceRoots);

		// Batch-final too: a recompile rebuilds property bags from the declared layout, undoing any per-asset retarget.
		const int32 NumBagsForRoot = RetargetPropertyBagTypes(RootObject, Redirects);

		if (NumPinsForRoot + NumReferencesForRoot + NumPathsForRoot + NumBagsForRoot > 0)
		{
			State.MarkPackageModified(RootObject->GetPackage());
		}
	}
}

void URigVMAdvancedCopyCustomization::RebuildAndRecompileHosts(FPostCopyRemapState& State) const
{
	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects = State.Redirects;
	const TMap<FName, FPostCopyRemapState::FCopiedAssetPaths>& PackageToAssetPath = State.PackageToAssetPath;

	// Regenerate ALL derived VM data only now: a public function's cached compilation data (compiled against the SOURCE types)
	// is reused by every consumer, so dirty every cache across the batch first, then recompile.
	{
		// Gather from the deduplicated, destination-filtered list: raw rename rows can resolve to SOURCE-outered hosts.
		TArray<IRigVMClientHost*> AllHosts;
		for (const TPair<FName, FPostCopyRemapState::FCopiedAssetPaths>& PackageAndAsset : PackageToAssetPath)
		{
			for (IRigVMClientHost* Host : State.GetHosts(PackageAndAsset.Value.NewPath))
			{
				AllHosts.AddUnique(Host);
			}
		}

		// Rebuild every function store from the remapped model first: header ExternalVariables hold type bindings in non-reflected fields.
		for (IRigVMClientHost* Host : AllHosts)
		{
			FRigVMClient* Client = Host->GetRigVMClient();
			if (Client == nullptr)
			{
				continue;
			}

			if (IRigVMGraphFunctionHost* FunctionHost = Host->GetRigVMGraphFunctionHost().GetInterface())
			{
				TArray<FName> BackwardsCompatiblePublicFunctions;
				TMap<URigVMLibraryNode*, FRigVMGraphFunctionHeader> OldHeaders;
				Client->PatchFunctionsOnLoad(FunctionHost, BackwardsCompatiblePublicFunctions, OldHeaders);
			}
		}

		// After EVERY store is rebuilt: re-point function reference headers that still name the SOURCE host (inside library graphs).
		for (IRigVMClientHost* Host : AllHosts)
		{
			if (FRigVMClient* Client = Host->GetRigVMClient())
			{
				Client->RepairFunctionReferenceHostsAfterDuplication(Redirects);
			}
		}

		// Only after every store is rebuilt: each function's preserved compilation data was compiled against the pre-remap stores.
		for (IRigVMClientHost* Host : AllHosts)
		{
			FRigVMClient* Client = Host->GetRigVMClient();
			if (Client == nullptr)
			{
				continue;
			}

			// Rebuild every reference node's pins from the repaired headers; refresh-in-place keeps same-named pins (type equality is by name).
			Client->RefreshLocalFunctionReferencePins();

			if (URigVMFunctionLibrary* Library = Client->GetFunctionLibrary())
			{
				for (URigVMLibraryNode* Function : Library->GetFunctions())
				{
					Client->DirtyGraphFunctionCompilationData(Function);
				}
			}
		}

		// The template caches were filled from pre-remap tokens during the per-asset recompiles; clear them so the recompile
		// below resolves each dispatch from its rewritten type token.
		for (IRigVMClientHost* Host : AllHosts)
		{
			if (FRigVMClient* Client = Host->GetRigVMClient())
			{
				Client->InvalidateTemplateNodeCaches();
			}
		}

		// Drop cached function compiles only now: earlier passes may have compiled functions with the pre-remap permutation.
		for (IRigVMClientHost* Host : AllHosts)
		{
			if (IRigVMGraphFunctionHost* FunctionHost = Host->GetRigVMGraphFunctionHost().GetInterface())
			{
				if (FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore())
				{
					Store->RemoveAllCompilationData();
				}
			}
		}

		// Callees before callers: a caller compiled first links against data its callee's recompile is about to replace.
		TMap<const URigVMFunctionLibrary*, IRigVMClientHost*> LibraryToHost;
		for (IRigVMClientHost* Host : AllHosts)
		{
			if (const URigVMFunctionLibrary* Library = Host->GetLocalFunctionLibrary())
			{
				LibraryToHost.Add(Library, Host);
			}
		}

		TMap<IRigVMClientHost*, TSet<IRigVMClientHost*>> HostCallees;
		for (IRigVMClientHost* Host : AllHosts)
		{
			RigVMPathUtils::ForEachFunctionReferenceNode(Host->GetAllModels(), [Host, &LibraryToHost, &HostCallees](URigVMFunctionReferenceNode& ReferenceNode)
			{
				const UObject* Function = ReferenceNode.GetReferencedFunctionHeader().LibraryPointer.GetLibraryNodePath().ResolveObject();
				const URigVMFunctionLibrary* Library = Function != nullptr ? Function->GetTypedOuter<URigVMFunctionLibrary>() : nullptr;
				IRigVMClientHost* const* Callee = Library != nullptr ? LibraryToHost.Find(Library) : nullptr;
				if (Callee != nullptr && *Callee != Host)
				{
					HostCallees.FindOrAdd(Host).Add(*Callee);
				}
			});
		}

		TSet<IRigVMClientHost*> CompiledHosts;
		TFunction<void(IRigVMClientHost*)> CompileWithCallees;
		CompileWithCallees = [&CompiledHosts, &HostCallees, &CompileWithCallees](IRigVMClientHost* Host)
		{
			if (CompiledHosts.Contains(Host))
			{
				return;
			}

			CompiledHosts.Add(Host);
			if (const TSet<IRigVMClientHost*>* Callees = HostCallees.Find(Host))
			{
				for (IRigVMClientHost* Callee : *Callees)
				{
					CompileWithCallees(Callee);
				}
			}
			// Refresh like a load before compiling: dispatch nodes otherwise keep the permutation they resolved this session.
			if (FRigVMClient* Client = Host->GetRigVMClient())
			{
				bool bIsCompiling = false;
				Client->RefreshAllModels(ERigVMLoadType::PostLoad, /*bEnablePostLoadHashing=*/false, bIsCompiling);
			}
			Host->RecompileVM();
		};

		for (IRigVMClientHost* Host : AllHosts)
		{
			CompileWithCallees(Host);
		}

		// Re-aim once more: a recompile re-caches whatever currently resolves, and the source is still mounted.
		for (UObject* RootObject : State.PackageRootObjects)
		{
			if (RedirectLeftoverSourceObjectReferences(RootObject, State.LoadedSourceToCopy) > 0)
			{
				State.MarkPackageModified(RootObject->GetPackage());
			}
		}
	}

}

void URigVMAdvancedCopyCustomization::RecompileAndSaveRemapModifiedPackages(FPostCopyRemapState& State) const
{
	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects = State.Redirects;

	// The non-RigVM Blueprints in the copy (actors, components, notifies): the engine compiled them before the passes above
	// moved their pins, so only this pass knows they need recompiling. RigVM-hosted ones were rebuilt by RecompileVM.
	{
		bool bAnyBlueprintQueued = false;
		for (UPackage* Package : State.ModifiedPackages)
		{
			ForEachObjectWithPackage(Package, [&bAnyBlueprintQueued](UObject* Object)
			{
				// RigVM-hosted Blueprints are excluded: the batch RecompileVM already rebuilt them.
				UBlueprint* Blueprint = Cast<UBlueprint>(Object);
				if (Blueprint != nullptr && Cast<IRigVMClientHost>(Object) == nullptr)
				{
					FBlueprintCompilationManager::QueueForCompilation(Blueprint);
					bAnyBlueprintQueued = true;
				}
				return true;
			}, EGetObjectsFlags::None);
		}
		if (bAnyBlueprintQueued)
		{
			FBlueprintCompilationManager::FlushCompilationQueueAndReinstance();
		}
	}

	TArray<UPackage*> ModifiedPackages = State.ModifiedPackages.Array();
	if (ModifiedPackages.Num() > 0)
	{
		// Soft references inside custom-serialized payloads (UOL fragments, compiled chooser/StateTree data) are reachable by no walk
		// or archive, but every FSoftObjectPath consults the redirect collector on save; register the copy's redirects for OUR save only.
		for (const TPair<FSoftObjectPath, FSoftObjectPath>& Redirect : Redirects)
		{
			GRedirectCollector.AddAssetPathRedirection(Redirect.Key, Redirect.Value);

			// Package-only soft paths (no asset name) need their own entry.
			GRedirectCollector.AddAssetPathRedirection(
				FSoftObjectPath(Redirect.Key.GetLongPackageName()), FSoftObjectPath(Redirect.Value.GetLongPackageName()));
		}

		// Scope guard: the save can throw or longjmp out, and entries left in the global collector would rewrite source saves.
		ON_SCOPE_EXIT
		{
			for (const TPair<FSoftObjectPath, FSoftObjectPath>& Redirect : Redirects)
			{
				GRedirectCollector.RemoveAssetPathRedirection(Redirect.Key);
				GRedirectCollector.RemoveAssetPathRedirection(FSoftObjectPath(Redirect.Key.GetLongPackageName()));
			}
		};

		constexpr bool bOnlyDirty = false;
		TArray<UPackage*> FailedPackages;
		FEditorFileUtils::PromptForCheckoutAndSave(ModifiedPackages, bOnlyDirty, /*bPromptToSave=*/false, &FailedPackages);
		for (const UPackage* FailedPackage : FailedPackages)
		{
			UE_LOGF(LogRigVMDeveloper, Warning,
				"AdvancedCopy: '%ls' did not save after the remap; the copy on disk may still reference the source.",
				*FailedPackage->GetName());
		}
	}
}

TMap<FSoftObjectPath, FSoftObjectPath> URigVMAdvancedCopyCustomization::BuildRedirectMap(const TArray<FAssetRenameData>& AllCopiedAssets)
{
	TMap<FSoftObjectPath, FSoftObjectPath> Redirects;
	Redirects.Reserve(AllCopiedAssets.Num());
	for (const FAssetRenameData& Rename : AllCopiedAssets)
	{
		if (!Rename.OldObjectPath.IsNull() && !Rename.NewObjectPath.IsNull() && Rename.OldObjectPath != Rename.NewObjectPath)
		{
			Redirects.Add(Rename.OldObjectPath, Rename.NewObjectPath);
		}
	}
	return Redirects;
}

bool URigVMAdvancedCopyCustomization::BatchContainsRigVMHost(const TArray<FAssetRenameData>& AllCopiedAssets)
{
	// The same host classes the module registers this customization for. Resolved from the registry record of the SOURCE (the copy
	// may not be in the registry yet) without loading anything; a class that is not even loaded cannot host a RigVM asset either.
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	for (const FAssetRenameData& Rename : AllCopiedAssets)
	{
		if (Rename.OldObjectPath.IsNull() || !Rename.OldObjectPath.GetSubPathString().IsEmpty())
		{
			continue;
		}

		const UClass* AssetClass = nullptr;
		const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(Rename.OldObjectPath, /*bIncludeOnlyOnDiskAssets=*/false);
		if (AssetData.IsValid())
		{
			AssetClass = AssetData.GetClass(EResolveClass::No);
		}
		else if (const UObject* LoadedSource = Rename.OldObjectPath.ResolveObject())
		{
			AssetClass = LoadedSource->GetClass();
		}

		if (AssetClass != nullptr
			&& (AssetClass->IsChildOf<URigVMRuntimeAsset>() || AssetClass->IsChildOf<URigVMHost>() || AssetClass->IsChildOf<URigVMBlueprint>()))
		{
			return true;
		}
	}
	return false;
}

bool URigVMAdvancedCopyCustomization::RemapVariableDescription(
	FRigVMGraphVariableDescription& InOutDesc,
	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
	bool bChanged = false;
	UObject* RedirectedTypeObject = nullptr;

	// Defensive: resolve CPPTypeObject against the redirect map in case the import was not redirected at patch time.
	if (InOutDesc.CPPTypeObject)
	{
		const FSoftObjectPath CurrentPath(InOutDesc.CPPTypeObject);
		if (const FSoftObjectPath* NewPath = Redirects.Find(CurrentPath))
		{
			if (UObject* NewObject = NewPath->TryLoad())
			{
				InOutDesc.CPPTypeObject = NewObject;
				RedirectedTypeObject = NewObject;
				bChanged = true;
			}
		}
	}

	// CPPTypeObjectPath is an FName payload the header patcher does not rewrite.
	if (!InOutDesc.CPPTypeObjectPath.IsNone())
	{
		const FSoftObjectPath CurrentPath(InOutDesc.CPPTypeObjectPath.ToString());
		if (const FSoftObjectPath* NewPath = Redirects.Find(CurrentPath))
		{
			InOutDesc.CPPTypeObjectPath = FName(*NewPath->ToString());
			bChanged = true;
			if (RedirectedTypeObject == nullptr)
			{
				RedirectedTypeObject = NewPath->ResolveObject();
			}
		}
	}

	// A user-defined STRUCT token is GUID-based and survives the copy; an ENUM token hashes the asset path, so it MUST change.
	// Leaving the source token makes both assets claim one type name, and whichever registers first wins (load-order dependent).
	if (const UEnum* RedirectedEnum = Cast<UEnum>(RedirectedTypeObject))
	{
		// Preserve any array wrapping: only the tail type name carries the path hash.
		int32 ArrayDimensions = 0;
		FString TailType = InOutDesc.CPPType;
		while (RigVMTypeUtils::IsArrayType(TailType))
		{
			TailType = RigVMTypeUtils::BaseTypeFromArrayType(TailType);
			++ArrayDimensions;
		}

		FString NewCPPType = RigVMTypeUtils::CPPTypeFromEnum(RedirectedEnum);
		for (int32 Dimension = 0; Dimension < ArrayDimensions; ++Dimension)
		{
			NewCPPType = RigVMTypeUtils::ArrayTypeFromBaseType(NewCPPType);
		}

		if (!NewCPPType.Equals(InOutDesc.CPPType, ESearchCase::CaseSensitive))
		{
			InOutDesc.CPPType = NewCPPType;
			bChanged = true;
		}
	}

	return bChanged;
}

void URigVMAdvancedCopyCustomization::RemapVariableTypesPostCopy(
	const FSoftObjectPath& CopiedAssetPath,
	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
#if WITH_EDITOR
	if (CopiedAssetPath.IsNull() || Redirects.Num() == 0)
	{
		return;
	}

	UObject* CopiedObject = CopiedAssetPath.TryLoad();
	if (!CopiedObject)
	{
		return;
	}

	// IRigVMEditorAssetInterface declares ChangeMemberVariableType and GetAssetVariables publicly; the runtime asset's are protected.
	IRigVMEditorAssetInterface* EditorInterface = nullptr;
	if (URigVMRuntimeAsset* RuntimeAsset = Cast<URigVMRuntimeAsset>(CopiedObject))
	{
		if (UObject* EditorOnly = static_cast<IRigVMRuntimeAssetInterface*>(RuntimeAsset)->GetEditorOnlyData())
		{
			EditorInterface = Cast<IRigVMEditorAssetInterface>(EditorOnly);
		}
	}
	else if (CopiedObject->Implements<URigVMEditorAssetInterface>())
	{
		EditorInterface = Cast<IRigVMEditorAssetInterface>(CopiedObject);
	}

	if (!EditorInterface)
	{
		return;
	}

	// Snapshot through the interface (public there, protected on the runtime asset).
	const TArray<FRigVMGraphVariableDescription> Variables = EditorInterface->GetAssetVariables();

	for (const FRigVMGraphVariableDescription& Var : Variables)
	{
		if (Var.CPPTypeObjectPath.IsNone())
		{
			continue;
		}

		const FSoftObjectPath OldTypePath(Var.CPPTypeObjectPath.ToString());
		const FSoftObjectPath* NewTypePath = Redirects.Find(OldTypePath);
		if (!NewTypePath)
		{
			continue;
		}

		UObject* NewTypeObject = NewTypePath->TryLoad();
		if (!NewTypeObject)
		{
			continue;
		}

		// Regenerate the CPPType from the REDIRECTED object: for a user-defined enum the string hashes the asset path. The object
		// alone names the element type; put the variable's array wrapping back.
		FString NewCPPType = RigVMTypeUtils::CPPTypeFromObject(NewTypeObject);
		if (NewCPPType.IsEmpty())
		{
			continue;
		}
		for (FString TailType = Var.CPPType; RigVMTypeUtils::IsArrayType(TailType); TailType = RigVMTypeUtils::BaseTypeFromArrayType(TailType))
		{
			NewCPPType = RigVMTypeUtils::ArrayTypeFromBaseType(NewCPPType);
		}

		// ChangeMemberVariableType is the supported mutation path; it rebuilds the bag entry and keeps the default value.
		const bool bChanged = EditorInterface->ChangeMemberVariableType(
			Var.Name,
			NewCPPType,
			Var.bPublic,
			/*bIsReadOnly=*/false,
			Var.DefaultValue);
	}

	// No explicit registry/model refresh or RecompileVM here: inside OnCopyComplete that asserted in RepopulatePins. The next recompile reconciles.
#endif
}

IRigVMClientHost* URigVMAdvancedCopyCustomization::FindClientHostForCopiedAsset(const FSoftObjectPath& NewObjectPath)
{
	if (NewObjectPath.IsNull())
	{
		return nullptr;
	}

	UObject* Loaded = NewObjectPath.TryLoad();
	if (!Loaded)
	{
		return nullptr;
	}

	// Every asset shape exposes the object that hosts its graphs: runtime assets and URigVMHost assets through
	// GetEditorOnlyData(), legacy Blueprints are the host themselves.
	UObject* HostCandidate = Loaded;
#if WITH_EDITORONLY_DATA
	if (URigVMRuntimeAsset* RuntimeAsset = Cast<URigVMRuntimeAsset>(Loaded))
	{
		HostCandidate = RuntimeAsset->GetEditorOnlyData();
	}
	else if (URigVMHost* RigVMHost = Cast<URigVMHost>(Loaded))
	{
		HostCandidate = RigVMHost->GetEditorOnlyData();
	}
#endif
	return HostCandidate != nullptr && HostCandidate->Implements<URigVMClientHost>() ? Cast<IRigVMClientHost>(HostCandidate) : nullptr;
}

// TODO: manual path scanning exists because RigVM stores object references as PATH TEXT inside values. Reflected soft paths
// are fixed up by the engine (ConsolidateObjects rewrites pointers, FSoftObjectPath::PreSavePath consults the redirect collector),
// but nothing reaches a path that is only a SUBSTRING of a serialized value. Storing proper soft references would remove this pass.
int32 URigVMAdvancedCopyCustomization::RemapSourcePathsInProperties(UObject* InCopiedObject, const TArray<RigVMPathUtils::FPathReplacement>& InSortedReplacements, const TArray<FString>& InSourceRoots)
{
	// Covers what identity replacement cannot: soft paths to SUB-OBJECTS (e.g. "<Asset>:EditorData.RigVMFunctionLibrary.Foo")
	// and FSTRING content, which no archive can reach. Subobjects are walked explicitly.
	int32 NumRemapped = 0;

	TArray<UObject*> ObjectsToWalk;
	ObjectsToWalk.Add(InCopiedObject);
	ForEachObjectWithOuter(InCopiedObject, [&ObjectsToWalk](UObject* Inner)
	{
		ObjectsToWalk.Add(Inner);
	}, EGetObjectsFlags::IncludeNestedObjects);

	// Pre-filter before the expensive scan: tens of thousands of redirects x every value is quadratic; a few prefix tests reject almost all.
	auto ApplyReplacements = [&InSortedReplacements, &InSourceRoots](const FString& InValue, FString& OutValue) -> bool
	{
		return RigVMPathUtils::ApplyPathReplacements(InValue, InSortedReplacements, InSourceRoots, OutValue);
	};

	for (UObject* Object : ObjectsToWalk)
	{
		bool bObjectChanged = false;

		// A live URigVM resolved its state under the OLD names; renaming its FunctionNames asserts at save. It recompiles on load.
		const bool bAllowNameRewrites = !Object->IsA<URigVM>();

		VisitPropertyValues(Object, [&ApplyReplacements, &bObjectChanged, &NumRemapped, bAllowNameRewrites](const FPropertyVisitorContext& Context)
		{
			if (IsInsideContainerKey(Context.Path))
			{
				return;
			}

			const FProperty* Property = Context.Path.Top().Property;
			void* ValuePtr = Context.Data.PropertyData;
			if (const FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(Property))
			{
				const FSoftObjectPath Current = SoftProperty->GetPropertyValue(ValuePtr).ToSoftObjectPath();
				FString NewPathString;
				if (!Current.IsNull() && ApplyReplacements(Current.ToString(), NewPathString))
				{
					SoftProperty->SetPropertyValue(ValuePtr, FSoftObjectPtr(FSoftObjectPath(NewPathString)));
					bObjectChanged = true;
					++NumRemapped;
				}
			}
			else if (const FStrProperty* StrProperty = CastField<FStrProperty>(Property))
			{
				FString NewValue;
				if (ApplyReplacements(StrProperty->GetPropertyValue(ValuePtr), NewValue))
				{
					StrProperty->SetPropertyValue(ValuePtr, NewValue);
					bObjectChanged = true;
					++NumRemapped;
				}
			}
			else if (const FNameProperty* NameProperty = CastField<FNameProperty>(Property))
			{
				// UAF stores full object paths as FNames (e.g. user-defined-enum paths), which no string pass sees.
				if (bAllowNameRewrites)
				{
					FString NewValue;
					if (ApplyReplacements(NameProperty->GetPropertyValue(ValuePtr).ToString(), NewValue))
					{
						NameProperty->SetPropertyValue(ValuePtr, FName(*NewValue));
						bObjectChanged = true;
						++NumRemapped;
					}
				}
			}
			else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				// A raw FSoftObjectPath member is an FStructProperty; left stale it becomes a HARD import of the source at save-time compile.
				if (StructProperty->Struct == TBaseStructure<FSoftObjectPath>::Get() ||
					StructProperty->Struct == TBaseStructure<FSoftClassPath>::Get())
				{
					FSoftObjectPath* Path = static_cast<FSoftObjectPath*>(ValuePtr);
					FString NewPathString;
					if (!Path->IsNull() && ApplyReplacements(Path->ToString(), NewPathString))
					{
						Path->SetPath(NewPathString);
						bObjectChanged = true;
						++NumRemapped;
					}
				}
			}
		});

		if (bObjectChanged)
		{
			Object->MarkPackageDirty();
		}
	}

	return NumRemapped;
}

int32 URigVMAdvancedCopyCustomization::RemapGraphPinReferences(UObject* InCopiedObject, const TMap<UObject*, UObject*>& SourceToCopy, const TArray<RigVMPathUtils::FPathReplacement>& InSortedReplacements, const TArray<FString>& InSourceRoots)
{
	// Pins are neither reflected nor serialized by non-persistent archives, so this is the ONLY pass that reaches them.
	int32 NumRemapped = 0;

	// Same reject test and idempotent rewrite as the other passes; pair invariants are precomputed once per batch.
	auto ApplyReplacements = [&InSortedReplacements, &InSourceRoots](const FString& InValue, FString& OutValue) -> bool
	{
		return RigVMPathUtils::ApplyPathReplacements(InValue, InSortedReplacements, InSourceRoots, OutValue);
	};

	TArray<UObject*> ObjectsToWalk;
	ObjectsToWalk.Add(InCopiedObject);
	ForEachObjectWithOuter(InCopiedObject, [&ObjectsToWalk](UObject* Inner)
	{
		ObjectsToWalk.Add(Inner);
	}, EGetObjectsFlags::IncludeNestedObjects);

	for (UObject* Object : ObjectsToWalk)
	{
		UEdGraphNode* Node = Cast<UEdGraphNode>(Object);
		if (Node == nullptr)
		{
			continue;
		}

		bool bNodeChanged = false;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin == nullptr)
			{
				continue;
			}

			if (Pin->DefaultObject != nullptr)
			{
				if (UObject* const* Replacement = SourceToCopy.Find(Pin->DefaultObject))
				{
					Pin->DefaultObject = *Replacement;
					bNodeChanged = true;
					++NumRemapped;
				}
			}

			// Weak, so no import, but a pin typed against the SOURCE enum/struct binds the copied graph to the original type.
			if (UObject* SubCategoryObject = Pin->PinType.PinSubCategoryObject.Get())
			{
				if (UObject* const* Replacement = SourceToCopy.Find(SubCategoryObject))
				{
					Pin->PinType.PinSubCategoryObject = *Replacement;
					bNodeChanged = true;
					++NumRemapped;
				}
			}

			FString NewValue;
			if (ApplyReplacements(Pin->DefaultValue, NewValue))
			{
				Pin->DefaultValue = NewValue;
				bNodeChanged = true;
				++NumRemapped;
			}
			if (ApplyReplacements(Pin->AutogeneratedDefaultValue, NewValue))
			{
				Pin->AutogeneratedDefaultValue = NewValue;
				bNodeChanged = true;
				++NumRemapped;
			}
		}

		if (bNodeChanged)
		{
			Node->MarkPackageDirty();
		}
	}

	return NumRemapped;
}

int32 URigVMAdvancedCopyCustomization::RedirectLeftoverSourceObjectReferences(UObject* InCopiedObject, const TMap<UObject*, UObject*>& SourceToCopy)
{
	// Must run AFTER every pass that regenerates derived data: a recompile rebuilds caches such as GraphReferencedObjects by
	// resolving what the graph points at, and with the source still mounted that is a SOURCE pointer.
	if (SourceToCopy.IsEmpty())
	{
		return 0;
	}

	FArchiveReplaceObjectRef<UObject> ReplaceArchive(InCopiedObject, SourceToCopy,
		EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::TrackReplacedReferences);
	return ReplaceArchive.GetReplacedReferences().Num();
}

void URigVMAdvancedCopyCustomization::BuildLoadedRedirectObjectMap(const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects, TMap<UObject*, UObject*>& OutSourceToCopy)
{
	// Built ONCE per copy: resolving tens of thousands of redirects per asset is millions of lookups.
	OutSourceToCopy.Reserve(Redirects.Num());
	for (const TPair<FSoftObjectPath, FSoftObjectPath>& Redirect : Redirects)
	{
		// ResolveObject, not TryLoad: only objects already in memory can be referenced by the caches being repaired.
		UObject* SourceObject = Redirect.Key.ResolveObject();
		UObject* CopyObject = Redirect.Value.ResolveObject();
		if (SourceObject != nullptr && CopyObject != nullptr && SourceObject != CopyObject)
		{
			OutSourceToCopy.Add(SourceObject, CopyObject);
		}
	}
}

int32 URigVMAdvancedCopyCustomization::RetargetPropertyBagTypes(UObject* InCopiedObject, const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
	// Property bags are the one consumer reference replacement cannot reach: UPropertyBag::GetOrCreateFromDescs builds the bag
	// struct in the TRANSIENT package, keyed by a hash of its descriptors and shared by every asset with that layout, and each
	// descriptor's ValueTypeObject is the SOURCE type. Resolve a bag whose descriptors name the copied types instead.
	int32 NumRetargeted = 0;

	TArray<UObject*> ObjectsToWalk;
	ObjectsToWalk.Add(InCopiedObject);
	ForEachObjectWithOuter(InCopiedObject, [&ObjectsToWalk](UObject* Inner)
	{
		ObjectsToWalk.Add(Inner);
	}, EGetObjectsFlags::IncludeNestedObjects);

	for (UObject* Object : ObjectsToWalk)
	{
		VisitPropertyValues(Object, [&Redirects, &NumRetargeted, Object](const FPropertyVisitorContext& Context)
		{
			const FStructProperty* StructProperty = CastField<FStructProperty>(Context.Path.Top().Property);
			if (StructProperty == nullptr || StructProperty->Struct != FInstancedPropertyBag::StaticStruct())
			{
				return;
			}

			FInstancedPropertyBag* Bag = static_cast<FInstancedPropertyBag*>(Context.Data.PropertyData);
			const UPropertyBag* BagStruct = Bag->GetPropertyBagStruct();
			if (BagStruct == nullptr)
			{
				return;
			}

			TArray<FPropertyBagPropertyDesc> Descs(BagStruct->GetPropertyDescs());
			bool bChanged = false;
			for (FPropertyBagPropertyDesc& Desc : Descs)
			{
				auto RetargetTypeObject = [&Redirects, &bChanged](TObjectPtr<const UObject>& InOutTypeObject)
				{
					if (InOutTypeObject == nullptr)
					{
						return;
					}
					if (const FSoftObjectPath* NewPath = Redirects.Find(FSoftObjectPath(InOutTypeObject.Get())))
					{
						if (const UObject* NewTypeObject = NewPath->ResolveObject())
						{
							InOutTypeObject = NewTypeObject;
							bChanged = true;
						}
					}
				};

				RetargetTypeObject(Desc.ValueTypeObject);
				RetargetTypeObject(Desc.KeyTypeObject);
			}

			if (!bChanged)
			{
				return;
			}

			// A different descriptor set hashes to a different bag: resolves to or creates the copied-type bag without touching the shared one.
			if (const UPropertyBag* NewBagStruct = UPropertyBag::GetOrCreateFromDescs(Descs))
			{
				if (NewBagStruct != BagStruct)
				{
					Bag->MigrateToNewBagStruct(NewBagStruct);
					Object->MarkPackageDirty();
					++NumRetargeted;
				}
			}
		});
	}

	return NumRetargeted;
}

void URigVMAdvancedCopyCustomization::FindAllClientHostsForCopiedAsset(const FSoftObjectPath& NewObjectPath, TArray<IRigVMClientHost*>& OutHosts)
{
	// An asset can own more than one host, and every known one is the asset itself or a direct child of it (a UAF asset's editor
	// data, an embedded StateTree's editor data); one level is enough, a nested walk would visit every actor of a copied level.
	if (IRigVMClientHost* OuterHost = FindClientHostForCopiedAsset(NewObjectPath))
	{
		OutHosts.Add(OuterHost);
	}

	UObject* Loaded = NewObjectPath.ResolveObject();
	if (Loaded == nullptr)
	{
		return;
	}

	TArray<UObject*> InnerObjects;
	GetObjectsWithOuter(Loaded, InnerObjects, EGetObjectsFlags::None);
	for (UObject* Inner : InnerObjects)
	{
		if (Inner->Implements<URigVMClientHost>())
		{
			IRigVMClientHost* Host = Cast<IRigVMClientHost>(Inner);
			if (Host != nullptr)
			{
				OutHosts.AddUnique(Host);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
