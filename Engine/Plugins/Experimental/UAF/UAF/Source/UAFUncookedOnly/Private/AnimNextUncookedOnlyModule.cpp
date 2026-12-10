// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextUncookedOnlyModule.h"

#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "Engine/Blueprint.h"
#include "Module/AnimNextModule.h"
#include "Modules/ModuleManager.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/UObjectIterator.h"
#include "MessageLogModule.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/UniversalObjectLocatorBindingType.h"
#include "Animation/AnimationAsset.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Algo/AnyOf.h"
#include "RigVMCore/RigVM.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/UnrealType.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "Engine/UserDefinedEnum.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node.h"
#include "Variables/AnimNextVariableReference.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "RigVMModel/RigVMController.h"
#include "UObject/GarbageCollection.h"
#include "UObject/LinkerLoad.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "Misc/StringBuilder.h"
#include "RigVMTypeUtils.h"

#if WITH_EDITOR
#include "AssetToolsModule.h"
#include "FileHelpers.h"
#include "IAssetTools.h"
#include "BindingPropertyUtils.h"
#include "Module/SystemReference.h"
#endif // WITH_EDITOR

#define LOCTEXT_NAMESPACE "AnimNextUncookedOnlyModule"

namespace UE::UAF::UncookedOnly
{

#if WITH_EDITOR
namespace Private
{
	static const FLazyName AssetPreRenameOwnerName = TEXT("UAFUncookedOnly");
}
#endif // WITH_EDITOR

void FModule::StartupModule()
{
	RegisterVariableBindingType("/Script/UAFUncookedOnly.AnimNextUniversalObjectLocatorBindingData", MakeShared<FUniversalObjectLocatorBindingType>());

#if WITH_EDITOR
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	AssetRenamedHandle = AssetRegistry.OnAssetRenamed().AddRaw(this, &FModule::HandleAssetRenamed);

	// OnAssetPostRename fires once per move (rename batch), after every asset is renamed and the move has saved.
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	AssetTools.RegisterOnAssetPreRenameDelegate(Private::AssetPreRenameOwnerName, FAssetPreRenameEvent::CreateRaw(this, &FModule::HandleAssetPreRename));
	AssetPostRenameHandle = AssetTools.OnAssetPostRename().AddRaw(this, &FModule::FinishMoveInUAFAssets);

	// No editor initial tick during an Advanced Copy: copied actors are reinstanced while their systems still call into source
	// classes. The systems that skipped it are ticked when the copy completes (FSystemReference::SuppressInitialTickInEditor).
	AdvancedCopyBeginHandle = AssetTools.GetOnAdvancedCopyPackagesBegin().AddLambda([]()
	{
		UE::UAF::FSystemReference::SuppressInitialTickInEditor(true);
	});
	AdvancedCopyCompleteHandle = AssetTools.GetOnAdvancedCopyPackagesComplete().AddLambda([](bool, const TArray<FAssetRenameData>&)
	{
		UE::UAF::FSystemReference::SuppressInitialTickInEditor(false);
	});

	// Copied label bindings point at the copied collections (reference consolidation) with the source collections' label Guids;
	// the copied collections regenerated theirs. Before the save, with the source -> copy map in hand.
	AdvancedCopyPreSaveHandle = AssetTools.GetOnAdvancedCopyPackagesPreSaveObjects().AddLambda([](const FDuplicatedObjects& InDuplicatedObjects)
	{
		BindingPropertyUtils::RemapLabelBindingsToDuplicatedCollections(InDuplicatedObjects);
	});
#endif // WITH_EDITOR
}

void FModule::ShutdownModule()
{
#if WITH_EDITOR
	if (FAssetRegistryModule* AssetRegistryModule = FModuleManager::GetModulePtr<FAssetRegistryModule>("AssetRegistry"))
	{
		AssetRegistryModule->Get().OnAssetRenamed().Remove(AssetRenamedHandle);
	}
	if (FAssetToolsModule* AssetToolsModule = FModuleManager::GetModulePtr<FAssetToolsModule>("AssetTools"))
	{
		AssetToolsModule->Get().UnregisterOnAssetPreRenameDelegate(Private::AssetPreRenameOwnerName);
		AssetToolsModule->Get().OnAssetPostRename().Remove(AssetPostRenameHandle);
		AssetToolsModule->Get().GetOnAdvancedCopyPackagesBegin().Remove(AdvancedCopyBeginHandle);
		AssetToolsModule->Get().GetOnAdvancedCopyPackagesComplete().Remove(AdvancedCopyCompleteHandle);
		AssetToolsModule->Get().GetOnAdvancedCopyPackagesPreSaveObjects().Remove(AdvancedCopyPreSaveHandle);
	}
#endif // WITH_EDITOR
	UnregisterVariableBindingType("/Script/UAFUncookedOnly.AnimNextUniversalObjectLocatorBindingData");
}

void FModule::RegisterVariableBindingType(FName InStructName, TSharedPtr<IVariableBindingType> InType)
{
	VariableBindingTypes.Add(InStructName, InType);
}

void FModule::UnregisterVariableBindingType(FName InStructName)
{
	VariableBindingTypes.Remove(InStructName);
}

TSharedPtr<IVariableBindingType> FModule::FindVariableBindingType(const UScriptStruct* InStruct) const
{
	return VariableBindingTypes.FindRef(*InStruct->GetPathName());
}

#if WITH_EDITOR
FGuid FModule::GetVariableGuidByName(const FName InName, const UObject* InObject) const
{
	FGuid Guid;

	if (InObject)
	{
		const_cast<UObject*>(InObject)->ConditionalPreload();
		
		auto GetGuidFromEditorData = [InName, &Guid](const UUAFRigVMAssetEditorData* EditorData)
		{
			if (UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(EditorData->FindEntry(InName)))
			{
				Guid = VariableEntry->GetGuid();
			}
		};
	
		if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InObject))
		{
			GetGuidFromEditorData(FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset));
		}
		else if (const UUAFRigVMAssetEditorData* EditorData = Cast<UUAFRigVMAssetEditorData>(InObject))
		{
			GetGuidFromEditorData(EditorData);
		}
		else if (const UScriptStruct* Struct = Cast<UScriptStruct>(InObject))
		{
			const FName RedirectedName = FProperty::FindRedirectedPropertyName(Struct, InName);	
			if (const FProperty* FoundProperty = Struct->FindPropertyByName(RedirectedName != NAME_None ? RedirectedName : InName))
			{
				Guid = FUtils::GenerateScriptStructPropertyGUID(FoundProperty);
			}
		}
		else if (const IRigVMRuntimeAssetInterface* RigVMRuntimeAssetInterface = Cast<IRigVMRuntimeAssetInterface>(InObject))
		{
			// Generate a guid from the path name of the property
			if (const FProperty* Property = RigVMRuntimeAssetInterface->FindGeneratedPropertyByName(InName))
			{
				Guid = FGuid::NewDeterministicGuid(Property->GetPathName());
			}
		}
		else if (const IRigVMEditorAssetInterface* EditorAssetInterface = Cast<IRigVMEditorAssetInterface>(InObject))
		{
			// Generate a guid from the path name of the property
			if (const FProperty* Property = EditorAssetInterface->GetRuntimeAssetInterface()->FindGeneratedPropertyByName(InName))
			{
				Guid = FGuid::NewDeterministicGuid(Property->GetPathName());
			}
		}
	}
	
	
	return Guid;
}

FName GetVariableNameByGuidRigVMRuntimeAsset(const FGuid InGuid, const IRigVMRuntimeAssetInterface* RigVMRuntimeAssetInterface)
{
	check(RigVMRuntimeAssetInterface);

	// Currently no lookup available for IRigVMRuntimeAssetInterface
	// So we must do a manual search
	TArray<FRigVMExternalVariable> Variables = const_cast<IRigVMRuntimeAssetInterface*>(RigVMRuntimeAssetInterface)->GetExternalVariables();
	FRigVMExternalVariable* FoundVariable = Variables.FindByPredicate( [InGuid](const FRigVMExternalVariable& ItSearch)
		{
			FGuid CompareGuid = ItSearch.GetProperty() != nullptr ? FGuid::NewDeterministicGuid(ItSearch.GetProperty()->GetPathName()) : FGuid();
			return CompareGuid == InGuid;
		});

	if (FoundVariable != nullptr)
	{
		return FoundVariable->GetName();
	}

	return NAME_None;
}

FName FModule::GetVariableNameByGuid(const FGuid InGuid, const UObject* InObject) const
{
	auto GetNameFromEditorData = [InGuid](const UUAFRigVMAssetEditorData* EditorData)-> FName
	{
		const UAnimNextVariableEntry* Entry = nullptr;
		EditorData->ForEachEntryOfType<UAnimNextVariableEntry>([InGuid, &Entry](const UAnimNextVariableEntry* VariableEntry)
			{
				if (VariableEntry->GetGuid() == InGuid)
				{
					Entry = VariableEntry;
					return false;
				}
				
				return true;
			});
		
		return Entry ? Entry->GetVariableName() : NAME_None;
	};
	
	
	if (InObject)
	{
		const_cast<UObject*>(InObject)->ConditionalPreload();
	
		if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InObject))
		{
			return GetNameFromEditorData(FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset));
		}
		else if (const UUAFRigVMAssetEditorData* EditorData = Cast<UUAFRigVMAssetEditorData>(InObject))
		{
			return GetNameFromEditorData(EditorData);
		}
		else if (const UScriptStruct* Struct = Cast<UScriptStruct>(InObject))
		{
			// Optimize using caching map?
			for (TFieldIterator<FProperty> PropertyIt(Struct); PropertyIt; ++PropertyIt)
			{
				const FGuid PropertyGuid = FUtils::GenerateScriptStructPropertyGUID(*PropertyIt);
				if (PropertyGuid == InGuid)
				{
					return PropertyIt->GetFName();
				}
			}
		}
		else if (const UBlueprintGeneratedClass* BpGenerated = Cast<UBlueprintGeneratedClass>(InObject))
		{
			return BpGenerated->FindBlueprintPropertyNameFromGuid(InGuid);
		}
		else if (const IRigVMRuntimeAssetInterface* RigVMRuntimeAssetInterface = Cast<IRigVMRuntimeAssetInterface>(InObject))
		{
			return GetVariableNameByGuidRigVMRuntimeAsset(InGuid, RigVMRuntimeAssetInterface);
		}
		else if (const IRigVMEditorAssetInterface* RigVMEditorAssetInterface = Cast<IRigVMEditorAssetInterface>(InObject))
		{
			// We assume that if we have a editor asset interface, we will also have a runtime asset interface
			return GetVariableNameByGuidRigVMRuntimeAsset(InGuid, RigVMEditorAssetInterface->GetRuntimeAssetInterface().GetInterface());
		}
	}
	
	return NAME_None;
}

void FModule::GetExternalVariablesForAsset(const UUAFRigVMAsset* InAsset, TArray<FRigVMExternalVariable>& OutVariables) const
{
	// This is the fallback used when the compiled property bags are out of date. Source the full
	// live view - including Input-scope variables - directly from editor data. Otherwise a variable
	// migrated to Input during load (before the input bag is regenerated) would be missing here and
	// its graph Get nodes would lose their pins during load-time repopulation.
	FUtils::GetExternalVariables(FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InAsset), OutVariables, /*bIncludeInputScope*/ true);
}

bool FModule::DoesAssetVariablesRequireCompilation(const UUAFRigVMAsset* InAsset) const
{
	UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InAsset);

	const bool bNeedsCompilation = !EditorData->bIsCompiling && (EditorData->bVMRecompilationRequired || EditorData->bVMRecompilationRequested);
	const bool bVariablesNotYetCompiled = EditorData->bIsCompiling && !EditorData->bHasCompiledVariables;

	return bNeedsCompilation || bVariablesNotYetCompiled;
}

namespace Private
{
	// Move fixes are applied only to anim-family assets, for two reasons: they are the assets likely to interact with
	// RigVM / UAF content, and UAF is in active development for UE5 while an engine-wide change to rename behavior is not
	// wanted for UE5.
	bool IsAnimAssetForMoveFixup(const UObject* InAsset)
	{
		if (InAsset->IsA<UAnimationAsset>() 
			|| InAsset->IsA<USkeleton>() 
			|| InAsset->IsA<USkeletalMesh>()
			|| InAsset->GetClass()->GetPackage()->GetName().StartsWith(TEXT("/Script/UAF")))
		{
			return true;
		}

		// @TODO: Hard-listing these anim classes to avoid a direct dependency on the Chooser and PoseSearch plugins.
		// Long term, consider an engine-wide change in UE6 so that UAF does not need to address these issues.
		static const FName AnimClassNames[] = { TEXT("ChooserTable"), TEXT("ProxyTable"), TEXT("ProxyAsset"), TEXT("PoseSearchDatabase"), TEXT("PoseSearchSchema") };
		for (const UClass* Class = InAsset->GetClass(); Class != nullptr; Class = Class->GetSuperClass())
		{
			for (const FName& ClassName : AnimClassNames)
			{
				if (Class->GetFName() == ClassName)
				{
					return true;
				}
			}
		}
		return false;
	}

	/**
	 * Prevents "ghost" assets after a move.
	 *
	 * A ghost asset is a second copy of a moved asset, rebuilt at its OLD path. It references subobjects that now live in
	 * the moved asset's package, so it either fails to save ("illegal reference to private object") or saves silently as
	 * a duplicate.
	 *
	 * Why it happens: UObject::Rename detaches only the top-level object from the old package's FLinkerLoad. The linker's
	 * export table still maps its entries to the moved subobjects. When anything later requests the old path (a preview
	 * pawn respawning, a pose search index rebuild, a stale string reference), FLinkerLoad::CreateExport finds no object
	 * under that name, builds a new one of the original class in the old package, and hands it the moved subobjects.
	 *
	 * The fix: once the old package holds no other asset, mark its export entries as failed. CreateExport returns null for
	 * a failed entry whether or not an object is attached, so nothing can be rebuilt there.
	 *
	 * This deliberately does not use FLinkerLoad::InvalidateExport: that is meant for discarded objects and clears pending
	 * load/PostLoad flags, while these objects live on. bExportLoadFailed is not read by Preload, EndLoad or
	 * ConditionalPostLoad, so anything still loading finishes normally.
	 */
	void RetireVacatedPackageExports(const FString& InOldObjectPath)
	{
		UPackage* OldPackage = FindPackage(nullptr, *FPackageName::ObjectPathToPackageName(InOldObjectPath));
		FLinkerLoad* OldLinker = OldPackage != nullptr ? OldPackage->GetLinker() : nullptr;
		if (OldLinker == nullptr)
		{
			return;
		}

		bool bHasRemainingAsset = false;
		ForEachObjectWithPackage(OldPackage, [&bHasRemainingAsset](UObject* Object)
		{
			bHasRemainingAsset = Object->IsAsset() && !Object->IsA<UObjectRedirector>();
			return !bHasRemainingAsset;
		}, EGetObjectsFlags::None);

		if (bHasRemainingAsset)
		{
			return;
		}

		// With a redirector the old path resolves to it, so no ghost can be rebuilt; leave the entries usable for old-path
		// imports of subobjects from packages not resaved yet.
		const FName AssetName(*FPackageName::ObjectPathToObjectName(InOldObjectPath));
		if (FindObjectFast<UObjectRedirector>(OldPackage, AssetName) != nullptr)
		{
			return;
		}

		// The old object paths are no longer valid: the objects they mapped to now live in the new package.
		for (FObjectExport& Export : OldLinker->ExportMap)
		{
			Export.bExportLoadFailed = true;
		}
	}

	// Replaces InOldPath where it is a whole path, not part of a longer name or path. Object paths compare case-insensitively.
	bool TryReplaceObjectPathString(FString& InOutString, const FString& InOldPath, const FString& InNewPath)
	{
		auto IsObjectPathNameChar = [](TCHAR InChar)
		{
			return FCString::Strchr(INVALID_OBJECTNAME_CHARACTERS, InChar) == nullptr;
		};

		auto IsPartOfLongerObjectPath = [&InOutString, &InOldPath, &IsObjectPathNameChar](int32 InFoundIndex)
		{
			// Find returns any place the characters occur, not places where the path occurs. The old path /Game/A/Foo.Foo is also "found" in:
			// -/Game/A/Foo.FooBar, a different asset whose name starts the same;
			// -/Other/Game/A/Foo.Foo, a longer path that contains ours.
			const int32 End = InFoundIndex + InOldPath.Len();
			const bool bStartsPath = InFoundIndex == 0 || (!IsObjectPathNameChar(InOutString[InFoundIndex - 1]) && InOutString[InFoundIndex - 1] != TEXT('/'));
			const bool bEndsPath = End == InOutString.Len() || !IsObjectPathNameChar(InOutString[End]);
			return !bStartsPath || !bEndsPath;
		};

		int32 NumReplaced = 0;
		TStringBuilder<256> Result;
		int32 CopiedUpTo = 0;
		for (int32 FoundPathIndex = InOutString.Find(InOldPath, ESearchCase::IgnoreCase); FoundPathIndex != INDEX_NONE;
			FoundPathIndex = InOutString.Find(InOldPath, ESearchCase::IgnoreCase, ESearchDir::FromStart, FoundPathIndex + 1))
		{
			if (FoundPathIndex >= CopiedUpTo && !IsPartOfLongerObjectPath(FoundPathIndex))
			{
				Result.Append(FStringView(InOutString).Mid(CopiedUpTo, FoundPathIndex - CopiedUpTo));
				Result.Append(InNewPath);
				CopiedUpTo = FoundPathIndex + InOldPath.Len();
				++NumReplaced;
			}
		}

		if (NumReplaced > 0)
		{
			Result.Append(FStringView(InOutString).Mid(CopiedUpTo));
			InOutString = Result.ToString();
		}

		return NumReplaced > 0;
	}

	// A move fixes object references but never strings, and UAF RigVM pin defaults embed exported object paths
	// as text (e.g. a node desc's StateTree). Rewrite them in loaded UAF graphs while old->new is known.
	void RemapObjectPathInPinDefaults(const FString& InOldObjectPath, const FString& InNewObjectPath, TSet<TWeakObjectPtr<UPackage>>& OutChangedPackages)
	{
		// Skip class default objects and archetypes: they are templates, not graphs owned by a moved asset.
		for (TObjectIterator<URigVMGraph> GraphIt(RF_ClassDefaultObject | RF_ArchetypeObject); GraphIt; ++GraphIt)
		{
			URigVMGraph* Graph = *GraphIt;
			UUAFRigVMAssetEditorData* EditorData = Graph->GetTypedOuter<UUAFRigVMAssetEditorData>();
			if (EditorData == nullptr)
			{
				continue;
			}

			TArray<TPair<FString, FString>> Remaps;
			for (const URigVMNode* Node : Graph->GetNodes())
			{
				TArray<TPair<const URigVMPin*, FString>> ChangedPins;
				for (const URigVMPin* Pin : Node->GetAllPinsRecursively())
				{
					FString DefaultValue = Pin->GetDefaultValue();
					if (TryReplaceObjectPathString(DefaultValue, InOldObjectPath, InNewObjectPath))
					{
						ChangedPins.Emplace(Pin, MoveTemp(DefaultValue));
					}
				}

				// Remap at the innermost pin carrying the path (e.g. a node desc's instanced-struct sub-pin):
				// a parent struct pin's composed default does not reliably import back.
				for (TPair<const URigVMPin*, FString>& ChangedPin : ChangedPins)
				{
					const FString SubPinPrefix = ChangedPin.Key->GetPinPath() + TEXT(".");
					const bool bHasChangedSubPin = ChangedPins.ContainsByPredicate([&SubPinPrefix](const TPair<const URigVMPin*, FString>& Other)
					{
						return Other.Key->GetPinPath().StartsWith(SubPinPrefix);
					});

					if (!bHasChangedSubPin)
					{
						Remaps.Emplace(ChangedPin.Key->GetPinPath(), MoveTemp(ChangedPin.Value));
					}
				}
			}

			if (Remaps.IsEmpty())
			{
				continue;
			}

			if (URigVMController* Controller = static_cast<IRigVMClientHost*>(EditorData)->GetOrCreateController(Graph))
			{
				for (const TPair<FString, FString>& Remap : Remaps)
				{
					Controller->SetPinDefaultValue(Remap.Key, Remap.Value, /*bResizeArrays=*/true, /*bSetupUndoRedo=*/false,
						/*bMergeUndoAction=*/false, /*bPrintPythonCommand=*/false, /*bSetValueOnLinkedPins=*/false);
				}
				EditorData->MarkPackageDirty();
				OutChangedPackages.Add(EditorData->GetPackage());
			}
		}
	}

	bool RemapPathsInString(FString& InOutString, const TArray<TPair<FString, FString>>& InRemaps)
	{
		bool bChanged = false;
		for (const TPair<FString, FString>& Remap : InRemaps)
		{
			bChanged |= TryReplaceObjectPathString(InOutString, Remap.Key, Remap.Value);
		}
		return bChanged;
	}

	// RigVM type names (EUserDefinedEnum_<Name>_<path hash>) are matched exactly rather than as paths: they sit inside
	// type strings such as TArray<...>, and the fixed-width hash after the name keeps one type name out of another.
	bool RemapTypeNamesInString(FString& InOutString, const TArray<TPair<FString, FString>>& InTypeNameRemaps)
	{
		bool bChanged = false;
		for (const TPair<FString, FString>& Remap : InTypeNameRemaps)
		{
			bChanged |= InOutString.ReplaceInline(*Remap.Key, *Remap.Value, ESearchCase::CaseSensitive) > 0;
		}
		return bChanged;
	}
}

// Fires once at the start of an AssetTools rename batch. OnAssetPostRename only follows a batch that succeeds, and some
// code renames assets without a batch (e.g. ObjectTools::RenameObjects), so what those left behind is dropped here.
bool FModule::HandleAssetPreRename(TConstArrayView<FAssetRenameData> InAssets, TArrayView<bool> OutNeedsRedirector)
{
	MovedObjectPaths.Reset();
	MovedEnumOldTokens.Reset();
	PackagesChangedByRename.Reset();
	return true;
}

// Fires once per renamed asset, synchronously inside the move, before the move saves. It does NOT fire once the whole
// move is done: that callback is IAssetTools::OnAssetPostRename, handled by FinishMoveInUAFAssets. Only work that gives
// the same result in any order happens here. Async loads are routinely in flight during a move; this loads nothing,
// so only GC is unsafe.
void FModule::HandleAssetRenamed(const FAssetData& InAssetData, const FString& InOldObjectPath)
{
	if (InOldObjectPath.IsEmpty() || IsGarbageCollecting())
	{
		return;
	}

	if (const UObject* Asset = InAssetData.FastGetAsset(/*bLoad=*/false); Asset != nullptr && Private::IsAnimAssetForMoveFixup(Asset))
	{
		// Stop the old path from rebuilding a ghost copy of this asset (see RetireVacatedPackageExports).
		Private::RetireVacatedPackageExports(InOldObjectPath);
	}
	if (const UUserDefinedEnum* MovedEnum = Cast<UUserDefinedEnum>(InAssetData.FastGetAsset(/*bLoad=*/false)))
	{
		// Recorded so RigVM function headers that still use this enum's old type name can be fixed after the move.
		// Built like RigVMTypeUtils::CPPTypeFromEnum, from the old name: the enum is already renamed here.
		MovedEnumOldTokens.Emplace(MovedEnum, FString::Printf(TEXT("EUserDefinedEnum_%s_%08x"),
			*FPackageName::ObjectPathToObjectName(InOldObjectPath), GetTypeHash(InOldObjectPath)));
	}
	MovedObjectPaths.Emplace(InOldObjectPath, InAssetData.GetObjectPathString());
	Private::RemapObjectPathInPinDefaults(InOldObjectPath, InAssetData.GetObjectPathString(), PackagesChangedByRename);
	RemapObjectPathInBindingPins(InOldObjectPath, InAssetData.GetObjectPathString());
}

/**
 * Keeps Blueprint UAF variable bindings (e.g. UAF Component Set/Get Variable nodes) bound across a move.
 *
 * A Blueprint pin whose type is FAnimNextVariableReference (or derived) stores its default as exported text that
 * embeds a hard path to the asset declaring the variable. A move never rewrites that text. This fixes that.
 */
void FModule::RemapObjectPathInBindingPins(const FString& InOldObjectPath, const FString& InNewObjectPath)
{
	// Skip class default objects and archetypes: they are templates, not nodes in a loaded Blueprint.
	for (TObjectIterator<UK2Node> NodeIt(RF_ClassDefaultObject | RF_ArchetypeObject); NodeIt; ++NodeIt)
	{
		UK2Node* Node = *NodeIt;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			// Any node, keyed on the pin instead: an unlinked input pin uses its default (a linked one gets its value
			// through routing), and only variable reference defaults embed the declaring asset's path.
			const UScriptStruct* PinStruct = Pin != nullptr ? Cast<UScriptStruct>(Pin->PinType.PinSubCategoryObject.Get()) : nullptr;
			if (PinStruct == nullptr 
				|| Pin->Direction != EGPD_Input 
				|| !Pin->LinkedTo.IsEmpty() 
				|| Pin->DefaultValue.IsEmpty()
				|| Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Struct 
				|| !PinStruct->IsChildOf(FAnimNextVariableReference::StaticStruct()))
			{
				continue;
			}

			FString DefaultValue = Pin->DefaultValue;
			if (Private::TryReplaceObjectPathString(DefaultValue, InOldObjectPath, InNewObjectPath))
			{
				Pin->DefaultValue = MoveTemp(DefaultValue);
				Node->MarkPackageDirty();
				PackagesChangedByRename.Add(Node->GetPackage());
			}
		}
	}
}

// Runs once after the whole rename / move batch to capture all moves (Avoids Enum1 moved -> AssetY moved -> Enum2 not yet moved).
// Fixes stale data stored in strings like function identifiers, enums, etc.
void FModule::FinishMoveInUAFAssets(const TArray<FAssetRenameData>& InRenamedAssets)
{
	TArray<TPair<FString, FString>> Remaps = MoveTemp(MovedObjectPaths);
	TSet<TWeakObjectPtr<UPackage>> RenameChangedPackages = MoveTemp(PackagesChangedByRename);
	TArray<TPair<TWeakObjectPtr<const UUserDefinedEnum>, FString>> EnumTokens = MoveTemp(MovedEnumOldTokens);
	if (Remaps.IsEmpty() || IsGarbageCollecting())
	{
		return;
	}

	// Everything this function changes is saved, including packages that already had unsaved edits: the move has
	// already saved, so a fix left dirty would be lost on restart. RigVM dirties packages on its own as well (e.g.
	// function reference updates), so packages that become dirty during this function are saved too.
	TArray<UPackage*> DirtyBeforeList;
	FEditorFileUtils::GetDirtyPackages(DirtyBeforeList);
	const TSet<UPackage*> DirtyBefore(DirtyBeforeList);

	TSet<UPackage*> ChangedPackages;
	auto MarkChanged = [&ChangedPackages](UObject* InObject)
	{
		InObject->MarkPackageDirty();
		ChangedPackages.Add(InObject->GetPackage());
	};

	// Old -> new RigVM type names of the moved enums. In the session the old names still resolve through RigVM's rename
	// alias; after a restart only the new ones do, and resolving an old one loads the enum by name mid-lookup.
	TSet<const UObject*> MovedEnums;
	TArray<FString> OldTokens;
	TArray<TPair<FString, FString>> TypeNameRemaps;
	for (const TPair<TWeakObjectPtr<const UUserDefinedEnum>, FString>& Pair : EnumTokens)
	{
		if (const UUserDefinedEnum* Enum = Pair.Key.Get())
		{
			MovedEnums.Add(Enum);
			OldTokens.Add(Pair.Value);
			const FString NewToken = RigVMTypeUtils::CPPTypeFromEnum(Enum);
			if (NewToken != Pair.Value)
			{
				TypeNameRemaps.Emplace(Pair.Value, NewToken);
			}
		}
	}

	// 0) Paths and type names kept as strings. A move fixes object and soft-object references but never paths kept in
	//    FString/FName properties (e.g. a function identifier's LibraryNodePath, StateTree editor data), nor the moved
	//    enums' type names (e.g. a dispatch node's resolved function name, a pin's TArray<...> type). Rewrite them in
	//    every loaded object owned by a UAF asset. Class default objects and archetypes are skipped: they are templates.
	TArray<UObject*> Objects;
	for (TObjectIterator<UUAFRigVMAssetEditorData> HostIt(RF_ClassDefaultObject | RF_ArchetypeObject); HostIt; ++HostIt)
	{
		UObject* Asset = HostIt->GetOutermostObject();
		Objects.Add(Asset);
		GetObjectsWithOuter(Asset, Objects, EGetObjectsFlags::IncludeNestedObjects);
	}

	for (UObject* Object : Objects)
	{
		// Skip compiled VMs: their derived state was resolved under the old names this session, and rewriting it makes
		// save-time function resolution assert.
		if (Object->IsA<URigVM>() || Object->GetTypedOuter<URigVM>() != nullptr)
		{
			continue;
		}

		bool bChanged = false;

		// The property visitor walks nested structs, containers and FInstancedStruct payloads.
		Object->GetClass()->Visit(Object, [&Remaps, &TypeNameRemaps, &bChanged](const FPropertyVisitorContext& Context)
		{
			const FProperty* Property = Context.Path.Top().Property;

			// Leave sets and map keys alone: editing them in place would break their hashing.
			if (Context.Path.Top().PropertyInfo == EPropertyVisitorInfoType::MapKey || CastField<FSetProperty>(Property) != nullptr)
			{
				return EPropertyVisitorControlFlow::StepOver;
			}

			// Do not follow object references: the visitor would walk into the referenced objects (and around cycles
			// in the object graph). Every object owned by a UAF asset is visited on its own in this loop anyway.
			if (CastField<FObjectPropertyBase>(Property) != nullptr || CastField<FInterfaceProperty>(Property) != nullptr)
			{
				return EPropertyVisitorControlFlow::StepOver;
			}

			if (CastField<FStrProperty>(Property) != nullptr)
			{
				FString& String = *static_cast<FString*>(Context.Data.PropertyData);
				bChanged |= Private::RemapPathsInString(String, Remaps);
				bChanged |= Private::RemapTypeNamesInString(String, TypeNameRemaps);
			}
			else if (CastField<FNameProperty>(Property) != nullptr)
			{
				FName& Name = *static_cast<FName*>(Context.Data.PropertyData);
				FString NameString = Name.ToString();
				const bool bPathsChanged = Private::RemapPathsInString(NameString, Remaps);
				if (Private::RemapTypeNamesInString(NameString, TypeNameRemaps) || bPathsChanged)
				{
					Name = FName(*NameString);
					bChanged = true;
				}
			}

			return EPropertyVisitorControlFlow::StepInto;
		});

		if (bChanged)
		{
			MarkChanged(Object);
		}
	}

	TSet<FString> NewObjectPaths;
	for (const TPair<FString, FString>& Remap : Remaps)
	{
		NewObjectPaths.Add(Remap.Value);
	}

	// 1) Regenerate, from the live graph, every UAF function whose interface uses a moved enum (this also pushes
	//    the new header to the function's loaded references).
	TSet<UUAFRigVMAssetEditorData*> HostsToRecompile;

	// Skip class default objects and archetypes: they are templates, not hosts owned by a moved asset.
	for (TObjectIterator<UUAFRigVMAssetEditorData> HostIt(RF_ClassDefaultObject | RF_ArchetypeObject); HostIt; ++HostIt)
	{
		UUAFRigVMAssetEditorData* Host = *HostIt;
		if (NewObjectPaths.Contains(Host->GetOutermostObject()->GetPathName()) || ChangedPackages.Contains(Host->GetPackage()))
		{
			HostsToRecompile.Add(Host);
		}

		FRigVMClient* Client = static_cast<IRigVMClientHost*>(Host)->GetRigVMClient();
		const URigVMFunctionLibrary* Library = Client != nullptr ? Client->GetFunctionLibrary() : nullptr;
		for (const URigVMLibraryNode* Function : Library != nullptr ? Library->GetFunctions() : TArray<URigVMLibraryNode*>())
		{
			const bool bUsesMovedEnum = Function->GetPins().ContainsByPredicate([&MovedEnums](const URigVMPin* Pin)
			{
				return MovedEnums.Contains(Pin->GetCPPTypeObject());
			});

			if (bUsesMovedEnum)
			{
				// UpdateGraphFunctionData rebuilds this function's header in its host's function store from the live
				// graph (argument types come from the pins, which rebuild the enum's name from the enum object) and
				// pushes the new header to the function's loaded references. RigVM only does this when the function
				// itself is edited, so after an enum move it has to be called explicitly.
				Client->UpdateGraphFunctionData(Function);
				MarkChanged(Host);
				HostsToRecompile.Add(Host);
			}
		}
	}

	// 2) Re-copy cached headers that name an old enum token or a moved function host, and record which UAF host
	//    calls which, for the recompile order below.
	TMap<UUAFRigVMAssetEditorData*, TSet<UUAFRigVMAssetEditorData*>> Callees;

	// Skip class default objects and archetypes: they are templates, not nodes in a loaded graph.
	for (TObjectIterator<URigVMFunctionReferenceNode> NodeIt(RF_ClassDefaultObject | RF_ArchetypeObject); NodeIt; ++NodeIt)
	{
		URigVMFunctionReferenceNode* ReferenceNode = *NodeIt;
		UUAFRigVMAssetEditorData* Caller = ReferenceNode->GetTypedOuter<UUAFRigVMAssetEditorData>();
		if (Caller == nullptr)
		{
			continue;
		}

		const FRigVMGraphFunctionHeader& CachedHeader = ReferenceNode->GetReferencedFunctionHeader();
		const FString LibraryNodePath = CachedHeader.LibraryPointer.GetLibraryNodePathString();
		const bool bNamesMovedHost = Algo::AnyOf(NewObjectPaths, [&LibraryNodePath](const FString& Path) { return LibraryNodePath.StartsWith(Path); });
		const bool bCachesOldToken = CachedHeader.Arguments.ContainsByPredicate([&OldTokens](const FRigVMGraphFunctionArgument& Argument)
		{
			const FString CPPType = Argument.CPPType.ToString();
			return OldTokens.ContainsByPredicate([&CPPType](const FString& Token) { return CPPType.Contains(Token); });
		});

		if (bNamesMovedHost || bCachesOldToken)
		{
			ReferenceNode->UpdateFunctionHeaderFromHost();
			MarkChanged(Caller);
			HostsToRecompile.Add(Caller);
		}

		const URigVMLibraryNode* Function = Cast<URigVMLibraryNode>(CachedHeader.LibraryPointer.GetLibraryNodePath().ResolveObject());
		if (UUAFRigVMAssetEditorData* Callee = Function != nullptr ? Function->GetTypedOuter<UUAFRigVMAssetEditorData>() : nullptr; Callee != nullptr && Callee != Caller)
		{
			Callees.FindOrAdd(Caller).Add(Callee);
		}
	}

	// 3) Recompile, callees before callers, so no caller compiles against invalidated function data.
	TSet<UUAFRigVMAssetEditorData*> Compiled;
	TFunction<void(UUAFRigVMAssetEditorData*)> CompileWithCallees = [&](UUAFRigVMAssetEditorData* Host)
	{
		if (Compiled.Contains(Host))
		{
			return;
		}

		Compiled.Add(Host);
		if (const TSet<UUAFRigVMAssetEditorData*>* HostCallees = Callees.Find(Host))
		{
			for (UUAFRigVMAssetEditorData* Callee : *HostCallees)
			{
				if (HostsToRecompile.Contains(Callee))
				{
					CompileWithCallees(Callee);
				}
			}
		}

		// The compiler takes each dispatch node's cached function, refresh those before compile to capture our work above.
		if (FRigVMClient* Client = static_cast<IRigVMClientHost*>(Host)->GetRigVMClient())
		{
			Client->RefreshAllModels(ERigVMLoadType::PostLoad, /*bEnablePostLoadHashing=*/false, Host->bIsCompiling);
		}

		static_cast<IRigVMClientHost*>(Host)->RecompileVM();
		MarkChanged(Host);
	};

	for (UUAFRigVMAssetEditorData* Host : HostsToRecompile)
	{
		CompileWithCallees(Host);
	}

	// Packages rewritten per rename (pin text, Blueprint variable bindings).
	for (const TWeakObjectPtr<UPackage>& Package : RenameChangedPackages)
	{
		if (UPackage* ChangedPackage = Package.Get())
		{
			ChangedPackages.Add(ChangedPackage);
		}
	}

	TArray<UPackage*> DirtyAfter;
	FEditorFileUtils::GetDirtyPackages(DirtyAfter);
	for (UPackage* Package : DirtyAfter)
	{
		if (!DirtyBefore.Contains(Package))
		{
			ChangedPackages.Add(Package);
		}
	}

	if (!ChangedPackages.IsEmpty())
	{
		FEditorFileUtils::PromptForCheckoutAndSave(ChangedPackages.Array(), /*bCheckDirty=*/false, /*bPromptToSave=*/false);
	}
}
#endif // WITH_EDITOR
}

#undef LOCTEXT_NAMESPACE 

IMPLEMENT_MODULE(UE::UAF::UncookedOnly::FModule, UAFUncookedOnly);
