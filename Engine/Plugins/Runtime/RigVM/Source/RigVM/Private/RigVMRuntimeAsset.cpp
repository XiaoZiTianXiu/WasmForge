// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMRuntimeAsset.h"

#include "RigVMHost.h"
#include "RigVMModule.h"
#include "RigVMCore/RigVMMemoryStorage.h"
#include "RigVMCore/RigVMScriptErrors.h"
#include "StructUtils/PropertyBag.h"
#include "Misc/StringOutputDevice.h"
#include "UObject/ObjectPtr.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UObjectHash.h"

#if WITH_EDITOR
#include "EdGraphSchema_K2.h"
#include "ScopedTransaction.h"
#endif

bool URigVMRuntimeAsset::IsUpToDate() const
{
	return RVMA_UpToDate == Status || RVMA_UpToDateWithWarnings == Status;
}

void URigVMRuntimeAsset::MarkAssetAsModified(FPropertyChangedEvent PropertyChangedEvent)
{
	MarkPackageDirty();
#if WITH_EDITOR
	PostEditChangeProperty(PropertyChangedEvent);
#endif
}

void URigVMRuntimeAsset::MarkAssetAsStructurallyModified(bool bSkipDirtyAssetStatus)
{
	TSharedPtr<TGuardValue<TEnumAsByte<ERigVMAssetStatus>>> StatusGuard;
	if (bSkipDirtyAssetStatus)
	{
		StatusGuard = MakeShared<TGuardValue<TEnumAsByte<ERigVMAssetStatus>>>(Status, Status);
	}
	MarkAssetAsModified();
}

const TArray<FString>& URigVMRuntimeAsset::GetRequiredPlugins(bool bRefresh) const
{
	if (bRefresh)
	{
		URigVMRuntimeAsset* MutableThis = const_cast<URigVMRuntimeAsset*>(this);
		MutableThis->GenerateRequiredPluginsData(true /* filter self references */);
	}

	return RequiredPlugins;
}

void URigVMRuntimeAsset::GenerateRequiredPluginsData(FRigVMExtendedExecuteContext& InContext)
{
	GenerateRequiredPluginsData(true /* filter self references */);
}

void URigVMRuntimeAsset::PostInitProperties()
{
	Super::PostInitProperties();
	
	ExecuteContext.SetContextPublicDataStruct(FRigVMExecuteContext::StaticStruct());
}

void URigVMRuntimeAsset::Initialize(UClass* InEditorOnlyDataClass)
{
	Variables.AddProperties({});
	ensure(Variables.GetPropertyBagStruct());

	const FString VMName = FString::Printf(TEXT("%s_VM"), *GetName());
	VM = NewObject<URigVM>(this, URigVM::StaticClass(), *VMName);
	
#if WITH_EDITORONLY_DATA
	check(EditorAsset.Get() == nullptr);

	// Intentionally NOT RF_Public: the editor asset is an inner subobject of the runtime asset,
	// reached only via the WITH_EDITORONLY_DATA-gated EditorAsset UPROPERTY. Without RF_Public,
	// the cooker has no top-level reachability path to keep it in non-editor cooks, so it cooks
	// out cleanly together with the UPROPERTY. No callers look it up by external name.
	const FString EditorAssetName = FString::Printf(TEXT("%s_EditorOnly"), *GetName());
	EditorAsset = NewObject<UObject>(this, InEditorOnlyDataClass, *EditorAssetName, RF_Transactional);
#endif
}

void URigVMRuntimeAsset::RemoveInstance(UObject* InInstance)
{
	UE::TScopeLock ArchetypeInstancesLock(ArchetypeInstancesMutex);

	ArchetypeInstances.Remove(InInstance);
}

void URigVMRuntimeAsset::GenerateRequiredPluginsData(bool bFilterSelfReferences)
{
	RequiredPlugins.Reset();
	if (VM)
	{
		VM->GetRequiredPlugins(RequiredPlugins);
	}

	const TArray<FRigVMExternalVariable> ExternalVariables = GetExternalVariables();
	for (const FRigVMExternalVariable& ExternalVariable : ExternalVariables)
	{
		if (!ExternalVariable.GetCPPTypeObject())
		{
			continue;
		}
		const FString PluginName = RigVMTypeUtils::GetPluginName(ExternalVariable.GetCPPTypeObject());
		if (!PluginName.IsEmpty())
		{
			RequiredPlugins.AddUnique(PluginName);
		}
	}
	
	// Remove self-reference (asset's own containing plugin is not an external dependency)
	if (bFilterSelfReferences)
	{
		const FString OwnPluginName = RigVMTypeUtils::GetPluginName(GetOutermost());
		if (!OwnPluginName.IsEmpty())
		{
			RequiredPlugins.Remove(OwnPluginName);
		}
	}
}

TScriptInterface<IRigVMRuntimeAssetInterface> IRigVMRuntimeAssetInterface::GetInterfaceOuter(const UObject* InObject)
{
	if (!InObject)
	{
		return nullptr;
	}
	 
	UObject* Outer = InObject->GetOuter();
	while (Outer)
	{
		if (Outer->Implements<URigVMRuntimeAssetInterface>())
		{
			return Outer;
		}
		Outer = Outer->GetOuter();
	}
	return nullptr;
}

void URigVMRuntimeAsset::PreSave(FObjectPreSaveContext SaveContext)
{
	Super::PreSave(SaveContext);
	GenerateRequiredPluginsData(true /* filter self references */);
}

void URigVMRuntimeAsset::PostLoad()
{
	Super::PostLoad();
#if WITH_EDITORONLY_DATA
	if (EditorAsset)
	{
		if (!EditorAsset->HasAnyFlags(RF_Transactional))
		{
			EditorAsset->SetFlags(RF_Transactional);
		}

		// Assets saved before the editor asset was created non-public have it, and its subobjects, marked RF_Public.
		// Clear the flag so the cooker doesn't harvest them into cooked packages.
		TArray<UObject*> EditorAssetObjects;
		EditorAssetObjects.Add(EditorAsset);
		GetObjectsWithOuter(EditorAsset, EditorAssetObjects, EGetObjectsFlags::IncludeNestedObjects);
		for (UObject* EditorAssetObject : EditorAssetObjects)
		{
			EditorAssetObject->ClearFlags(RF_Public);
		}

		EditorAsset->PostLoad();
	}
#endif
}

void URigVMRuntimeAsset::PreDuplicate(FObjectDuplicationParameters& DupParams)
{
	Super::PreDuplicate(DupParams);
#if WITH_EDITORONLY_DATA
	EditorAsset->PreDuplicate(DupParams);
#endif
}

void URigVMRuntimeAsset::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);
#if WITH_EDITORONLY_DATA
	const FString NewEditorAssetName = FString::Printf(TEXT("%s_EditorOnly"), *GetName());
	EditorAsset->Rename(*NewEditorAssetName, this, REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
#endif
}

void URigVMRuntimeAsset::PostRename(UObject* OldOuter, const FName OldName)
{
	Super::PostRename(OldOuter, OldName);
#if WITH_EDITORONLY_DATA
	// Whenever the asset is renamed/moved, generated classes parented to the old package
	// are not moved to the new package automatically (see FAssetRenameManager), so we
	// have to manually perform the move/rename, to avoid invalid reference to the old package
	
	// Note: while asset duplication doesn't duplicate the classes either, it is not a problem there
	// because we always recompile in post duplicate.
	TArray<UObject*> Objects;
	GetObjectsWithOuter(OldOuter->GetPackage(), Objects, EGetObjectsFlags::None);
	for (UObject* Object : Objects)
	{
		if (URigVMMemoryStorageGeneratorClass* MemoryClass = Cast<URigVMMemoryStorageGeneratorClass>(Object))
		{
			MemoryClass->Rename(nullptr, GetPackage(), REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
		}
	}

	// Store the RuntimeAsset's old/new paths for EditorAsset to use in its PostRename.
	// This is needed because by the time EditorAsset::PostRename is called, we've lost
	// access to the old package path (OldOuter for EditorAsset will be this RuntimeAsset,
	// which has already been moved to the new location).
	PreRenameOldAssetPath = FString::Printf(TEXT("%s.%s"), *OldOuter->GetPathName(), *OldName.ToString());
	PreRenameNewAssetPath = GetPathName();

	if (EditorAsset)
	{
		const FString OldEditorAssetName = EditorAsset->GetName();
		const FString NewEditorAssetName = FString::Printf(TEXT("%s_EditorOnly"), *GetName());

		EditorAsset->Rename(*NewEditorAssetName, this, REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);

		// When moving (name unchanged), Rename() returns early without calling PostRename.
		// Call it directly to ensure EditorAsset processes the path change.
		if (OldEditorAssetName == NewEditorAssetName)
		{
			EditorAsset->PostRename(this, EditorAsset->GetFName());
		}
	}

	// Clear after EditorAsset has used them
	PreRenameOldAssetPath.Empty();
	PreRenameNewAssetPath.Empty();
#endif
}

void URigVMRuntimeAsset::MarkInstancesAsGarbage()
{
	// Clean up archetype instances before destroying the asset
	TArray<UObject*> InstancesToDestroy = GetArchetypeInstances(false);
	for (UObject* Instance : InstancesToDestroy)
	{
		if (IsValid(Instance))
		{
			Instance->MarkAsGarbage();
		}
	}

	// Taken here rather than around the whole function because GetArchetypeInstances locks internally.
	UE::TScopeLock ArchetypeInstancesLock(ArchetypeInstancesMutex);
	ArchetypeInstances.Empty();
}

TArray<FRigVMExternalVariable> URigVMRuntimeAsset::GetExternalVariables() 
{
	TArray<FRigVMExternalVariable> ExternalVariables;
	TArray<FRigVMGraphVariableDescription> GraphVariables = GetAssetVariables();
	Algo::Transform(GraphVariables, ExternalVariables, [](const FRigVMGraphVariableDescription& Variable)
		{
			return RigVMVariableUtils::ExternalVariableFromRigVMVariableDescription(Variable);
		});

	for (FRigVMExternalVariable& Variable : ExternalVariables)
	{
		if (const FProperty* Property = FindGeneratedPropertyByName(Variable.GetName()))
		{
			Variable.SetProperty(Property);
			Variable.SetMemory(Variables.GetDataByName<uint8>(Property->GetFName()));
		}
	}
	return ExternalVariables;
}

TArray<FRigVMGraphVariableDescription> URigVMRuntimeAsset::GetAssetVariables() const
{
	TArray<FRigVMGraphVariableDescription> VariableDescs;

	const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
	TConstArrayView<FPropertyBagPropertyDesc> PropertyDescs = PropertyBag->GetPropertyDescs();
	VariableDescs.Reserve(PropertyDescs.Num());

	for (int32 PropertyIndex=0; PropertyIndex<PropertyDescs.Num(); PropertyIndex++)
	{
		const FPropertyBagPropertyDesc& Desc = PropertyDescs[PropertyIndex];
		FRigVMGraphVariableDescription& NewVariable = VariableDescs.Add_GetRef(RigVMVariableUtils::VariableDescriptionFromPropertyDesc(Desc));
		NewVariable.DefaultValue = Variables.GetDataAsString(PropertyIndex);
	}
	
	return VariableDescs;
}

FRigVMGraphVariableDescription URigVMRuntimeAsset::FindAssetVariable(const FName& InName) const
{
	const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
	TConstArrayView<FPropertyBagPropertyDesc> PropertyDescs = PropertyBag->GetPropertyDescs();

	for (int32 PropertyIndex=0; PropertyIndex<PropertyDescs.Num(); PropertyIndex++)
	{
		const FPropertyBagPropertyDesc& Desc = PropertyDescs[PropertyIndex];
#if WITH_EDITOR
		if (Desc.GetMetaData(FRigVMPropertyDescription::MD_DisplayName).Equals(InName.ToString()))
#else
		if (Desc.Name.IsEqual(InName))
#endif
		{
			FRigVMGraphVariableDescription Result = RigVMVariableUtils::VariableDescriptionFromPropertyDesc(Desc);
			Result.DefaultValue = Variables.GetDataAsStringByNameSafe(Desc.Name);
			return Result;
		}
	}
	
	return FRigVMGraphVariableDescription();
}

int32 URigVMRuntimeAsset::GetVariableIndex(const FName& InName) const
{
	const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
	TConstArrayView<FPropertyBagPropertyDesc> PropertyDescs = PropertyBag->GetPropertyDescs();

	for (int32 PropertyIndex = 0; PropertyIndex < PropertyDescs.Num(); PropertyIndex++)
	{
		const FPropertyBagPropertyDesc& Desc = PropertyDescs[PropertyIndex];
#if WITH_EDITOR
		if (Desc.GetMetaData(FRigVMPropertyDescription::MD_DisplayName).Equals(InName.ToString()))
#else
		if (Desc.Name.IsEqual(InName))
#endif
		{
			return PropertyIndex;
		}
	}

	return INDEX_NONE;
}

int32 URigVMRuntimeAsset::GetVariableIndex(const FGuid& InGuid) const
{
	const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();

	// Find the variable by GUID
	const FPropertyBagPropertyDesc* FoundDesc = PropertyBag->FindPropertyDescByID(InGuid);
	if (!FoundDesc)
	{
		return INDEX_NONE;
	}

	// Return the cached index if valid
	const int32 CachedIndex = FoundDesc->GetCachedIndex();
	if (CachedIndex != INDEX_NONE)
	{
		return CachedIndex;
	}

	// Fallback: find the index by iterating through all descriptors
	TConstArrayView<FPropertyBagPropertyDesc> PropertyDescs = PropertyBag->GetPropertyDescs();
	for (int32 PropertyIndex = 0; PropertyIndex < PropertyDescs.Num(); PropertyIndex++)
	{
		if (&PropertyDescs[PropertyIndex] == FoundDesc)
		{
			return PropertyIndex;
		}
	}

	return INDEX_NONE;
}

const TArray<UAssetUserData*>* URigVMRuntimeAsset::GetAssetUserDataArray() const
{
#if WITH_EDITOR
	if (IsRunningCookCommandlet())
	{
		return &ToRawPtrTArrayUnsafe(AssetUserData);
	}
	else
	{
		static thread_local TArray<TObjectPtr<UAssetUserData>> CachedAssetUserData;
		CachedAssetUserData.Reset();
		CachedAssetUserData.Append(AssetUserData);
		CachedAssetUserData.Append(AssetUserDataEditorOnly);
		return &ToRawPtrTArrayUnsafe(CachedAssetUserData);
	}
#else
	return &ToRawPtrTArrayUnsafe(AssetUserData);
#endif
}

FProperty* URigVMRuntimeAsset::FindGeneratedPropertyByName(const FName& InName)
{
	const FName SanitizedName = Variables.SanitizePropertyName(InName);
	return Variables.FindPropertyByName(SanitizedName);
}

#if WITH_EDITOR

namespace UE::RigVM::Private
{
	// variables live in a property bag, which supports a single array level of a primitive, struct, enum or object type
	static bool IsSupportedVariableType(const FString& InCPPType, const UObject* InCPPTypeObject)
	{
		// IsArrayType only checks the prefix, and FRigVMPropertyDescription verifies the closing bracket
		const bool bIsArray = RigVMTypeUtils::IsArrayType(InCPPType);
		if (bIsArray && !InCPPType.EndsWith(TEXT(">")))
		{
			return false;
		}

		const FString BaseCPPType = bIsArray ? RigVMTypeUtils::BaseTypeFromArrayType(InCPPType) : InCPPType;
		if (BaseCPPType.IsEmpty() || RigVMTypeUtils::IsArrayType(BaseCPPType))
		{
			return false;
		}

		if (InCPPTypeObject)
		{
			// mirrors the check in the FRigVMPropertyDescription constructor
			if (const UClass* Class = Cast<UClass>(InCPPTypeObject))
			{
				const bool bIsSupportedInterface = ::RigVMCore::SupportsUInterfaces() && Class->IsChildOf<UInterface>();
				return bIsSupportedInterface || ::RigVMCore::SupportsUObjects();
			}
			return true;
		}

		// FText is left out, since CheckCPPTypeIntegrity requires a type object for it
		static const FLazyName* const PrimitiveTypeNames[] = {
			&RigVMTypeUtils::BoolTypeName,
			&RigVMTypeUtils::UInt8TypeName,
			&RigVMTypeUtils::IntTypeName,
			&RigVMTypeUtils::Int32TypeName,
			&RigVMTypeUtils::UInt32TypeName,
			&RigVMTypeUtils::Int64TypeName,
			&RigVMTypeUtils::UInt64TypeName,
			&RigVMTypeUtils::FloatTypeName,
			&RigVMTypeUtils::DoubleTypeName,
			&RigVMTypeUtils::FNameTypeName,
			&RigVMTypeUtils::FStringTypeName
		};
		const FName BaseCPPTypeName(*BaseCPPType);
		for (const FLazyName* PrimitiveTypeName : PrimitiveTypeNames)
		{
			if (BaseCPPTypeName == PrimitiveTypeName->Resolve())
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * Returns every metadata key currently on a variable's property.
	 *
	 * Capture this before removing a property that is about to be rebuilt, and pass it to
	 * MakeRebuildDescription.
	 */
	TMap<FName, FString> GetVariableMetaData(const FRigVMPropertyBag& InVariables, const FName& InName)
	{
		if (const FProperty* Property = InVariables.FindPropertyByName(InName))
		{
			if (const TMap<FName, FString>* MetaData = Property->GetMetaDataMap())
			{
				return *MetaData;
			}
		}
		return TMap<FName, FString>();
	}

	/**
	 * Builds the description used to re-add a variable's property, keeping the metadata the
	 * description does not author.
	 *
	 * Use this in place of PropertyDescriptionFromVariableDescription whenever an existing property
	 * is being rebuilt: a description authors only a fixed handful of keys, so building one directly
	 * drops every other key the property held. InPriorMetaData is the property's metadata as
	 * captured by GetVariableMetaData before its removal.
	 *
	 * The description is overlaid last, so it wins on every key it authors. This relies on it
	 * authoring those keys unconditionally, including the false case - if it ever omitted a false
	 * flag instead, the stale prior value would survive here and the flag could not be cleared.
	 */
	FRigVMPropertyDescription MakeRebuildDescription(const FRigVMGraphVariableDescription& InVariable, TMap<FName, FString> InPriorMetaData)
	{
		FRigVMPropertyDescription Description = RigVMVariableUtils::PropertyDescriptionFromVariableDescription(InVariable, true);

		InPriorMetaData.Append(Description.MetaData);
		Description.MetaData = MoveTemp(InPriorMetaData);
		return Description;
	}
}

bool URigVMRuntimeAsset::RemoveMemberVariable(const FName& InName)
{
	FRigVMAssetVariablesChangeScope VariablesChangeScope(this, InName);
	
	Modify();
	const FName SanitizedName = Variables.SanitizePropertyName(InName);
	return Variables.RemovePropertyByName(SanitizedName) == EPropertyBagAlterationResult::Success;
}

bool URigVMRuntimeAsset::BulkRemoveMemberVariables(const TArray<FName>& InNames)
{
	FRigVMAssetVariablesChangeScope VariablesChangeScope(this, NAME_None);
	
	Modify();
	TArray<FName> SanitizedNames;
	Algo::Transform(InNames, SanitizedNames, [this](const FName& InName)
		{
			return Variables.SanitizePropertyName(InName);
		});
	EPropertyBagAlterationResult Result = Variables.RemovePropertiesByName(SanitizedNames);
	Variables.Refresh();
	return Result == EPropertyBagAlterationResult::Success;
}

bool URigVMRuntimeAsset::RenameMemberVariable(const FName& InOldName, const FName& InNewName)
{
	if (FindGeneratedPropertyByName(InNewName) != nullptr)
	{
		return false;
	}

	FRigVMGraphVariableDescription Variable = FindAssetVariable(InOldName);
	if (!Variable.Name.IsNone())
	{
		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InOldName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InOldName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, InNewName);
		Modify();

		// Renaming the property is not enough since we need to also modify the metadata to account for the change to DisplayName
		if (Variables.RemovePropertyByName(InOldName) == EPropertyBagAlterationResult::Success)
		{
			Variable.Name = InNewName;
			FRigVMPropertyDescription NewDesc = UE::RigVM::Private::MakeRebuildDescription(Variable, MoveTemp(PriorMetaData));
			Variables.AddProperties({NewDesc});

			// Restore original index
			if (OriginalIndex != INDEX_NONE)
			{
				SetVariableIndex(Variable.Name, OriginalIndex);
			}

			return true;
		}
	}
	
	return false;
}

bool URigVMRuntimeAsset::ChangeMemberVariableType(const FName& InName, const FString& InCPPType, bool bIsPublic, bool bIsReadOnly, FString InDefaultValue)
{
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		FString NewCPPType = InCPPType;
		TObjectPtr<UObject> NewCPPTypeObject = nullptr;

		// scripting passes object paths as well as cpp types, and FixCPPTypeAndObject only resolves cpp types.
		// build the type from the object directly, since a lookup by its short name could find a different object.
		const bool bIsArray = RigVMTypeUtils::IsArrayType(InCPPType);
		const FString InBaseCPPType = bIsArray ? RigVMTypeUtils::BaseTypeFromArrayType(InCPPType) : InCPPType;
		const bool bIsObjectPath = InBaseCPPType.StartsWith(TEXT("/"));
		if (bIsObjectPath)
		{
			NewCPPTypeObject = RigVMTypeUtils::FindObjectFromCPPTypeObjectPath(InBaseCPPType);
			if (NewCPPTypeObject)
			{
				NewCPPType = RigVMTypeUtils::CPPTypeFromObject(NewCPPTypeObject);
				if (bIsArray)
				{
					NewCPPType = RigVMTypeUtils::ArrayTypeFromBaseType(NewCPPType);
				}
			}
		}
		else
		{
			// an unresolved type comes back empty from FixCPPTypeAndObject
			RigVMTypeUtils::FixCPPTypeAndObject(NewCPPType, NewCPPTypeObject);
		}
		const FString NewBaseCPPType = RigVMTypeUtils::IsArrayType(NewCPPType) ? RigVMTypeUtils::BaseTypeFromArrayType(NewCPPType) : NewCPPType;
		if ((bIsObjectPath && NewCPPTypeObject == nullptr) || NewCPPType.IsEmpty() ||
			(NewCPPTypeObject == nullptr && RigVMTypeUtils::RequiresCPPTypeObject(NewBaseCPPType)))
		{
			UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(FString::Printf(TEXT("Cannot change the type of the variable '%s'. The type '%s' could not be found."), *InName.ToString(), *InCPPType));
			return false;
		}

		// reject types the property bag can't store, as the variable would be removed and not re-added
		if (!UE::RigVM::Private::IsSupportedVariableType(NewCPPType, NewCPPTypeObject))
		{
			UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(FString::Printf(TEXT("Cannot change the type of the variable '%s'. The type '%s' is not supported."), *InName.ToString(), *InCPPType));
			return false;
		}

		const FRigVMGraphVariableDescription OldVariable = Variable;

		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, Variable.Name);
		Modify();
		if (!RemoveMemberVariable(InName))
		{
			return false;
		}

		Variable.CPPType = NewCPPType;
		Variable.CPPTypeObject = NewCPPTypeObject;
		Variable.CPPTypeObjectPath = NAME_None;
		Variable.bPublic = bIsPublic;
		Variable.bPrivate = bIsReadOnly;
		Variable.DefaultValue = InDefaultValue;
		// copied, since the restore below may need the metadata again
		FRigVMPropertyDescription Description = UE::RigVM::Private::MakeRebuildDescription(Variable, PriorMetaData);

		const int32 NumVariablesBeforeAdd = Variables.Num();
		Variables.AddProperties({Description});

		// never lose the variable: if the new type couldn't be added, put the old one back
		const bool bChanged = Variables.Num() > NumVariablesBeforeAdd;
		if (!bChanged)
		{
			UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(FString::Printf(TEXT("Cannot change the type of the variable '%s'. The type '%s' could not be added, the variable was restored."), *InName.ToString(), *InCPPType));
			Variables.AddProperties({UE::RigVM::Private::MakeRebuildDescription(OldVariable, MoveTemp(PriorMetaData))});
		}

		// Restore original index
		if (OriginalIndex != INDEX_NONE)
		{
			SetVariableIndex(Variable.Name, OriginalIndex);
		}

		return bChanged;
	}
	return false;
}

bool URigVMRuntimeAsset::SetVariableIndex(const FName& InName, int32 NewIndex)
{
	// Find the variable by name to get its GUID
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		return SetVariableIndex(Variable.Guid, NewIndex);
	}
	return false;
}

bool URigVMRuntimeAsset::SetVariableIndex(const FGuid& InVariableGuid, int32 NewIndex)
{
	// Find the source property descriptor by GUID
	const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
	const FPropertyBagPropertyDesc* SourceDesc = PropertyBag->FindPropertyDescByID(InVariableGuid);
	if (!SourceDesc)
	{
		return false;
	}

	// Get current index for comparison
	const int32 OldIndex = SourceDesc->GetCachedIndex();
	if (OldIndex == INDEX_NONE)
	{
		return false; // Invalid cached index
	}

	// No change needed
	if (OldIndex == NewIndex)
	{
		return true;
	}

	// Get target property descriptor at NewIndex (no array copy needed!)
	const FPropertyBagPropertyDesc* TargetDesc = PropertyBag->FindPropertyDescByIndex(NewIndex);
	if (!TargetDesc)
	{
		return false; // Invalid index
	}

	const FName SourceName = SourceDesc->Name;
	const FName TargetName = TargetDesc->Name;

#if WITH_EDITOR
	// Get the display name for the change scope
	const FName VariableDisplayName = *SourceDesc->GetMetaData(FRigVMPropertyDescription::MD_DisplayName);
#else
	const FName VariableDisplayName = SourceName;
#endif

	// Modify for undo/redo
	Modify();

	// Scope for variables change notification
	FRigVMAssetVariablesChangeScope VariablesChangeScope(this, VariableDisplayName);

	// Use the property bag's built-in reorder functionality with property names
	// When moving down (OldIndex < NewIndex), insert after the target
	// When moving up (OldIndex > NewIndex), insert before the target
	const bool bInsertBefore = (OldIndex > NewIndex);
	const EPropertyBagAlterationResult Result = Variables.ReorderProperty(SourceName, TargetName, bInsertBefore);
	Variables.Refresh();

	if (Result != EPropertyBagAlterationResult::Success)
	{
		return false;
	}

	return true;
}

FText URigVMRuntimeAsset::GetVariableTooltip(const FName& InName) const
{
	return FText::FromString(GetVariableMetadataValue(InName, FBlueprintMetadata::MD_Tooltip));
}

bool URigVMRuntimeAsset::SetVariableTooltip(const FName& InName, const FText& InTooltip)
{
	return SetVariableMetadataValue(InName, FBlueprintMetadata::MD_Tooltip, InTooltip.ToString());
}

FString URigVMRuntimeAsset::GetVariableCategory(const FName& InName) const
{
	return GetVariableMetadataValue(InName, TEXT("Category"));
}

bool URigVMRuntimeAsset::SetVariableCategory(const FName& InName, const FString& InCategory)
{
	return SetVariableMetadataValue(InName, TEXT("Category"), InCategory);
}

FString URigVMRuntimeAsset::GetVariableMetadataValue(const FName& InName, const FName& InKey) const
{
	if (const FProperty* Property = Variables.FindPropertyByName(InName))
	{
		return Property->GetMetaData(InKey);
	}
	return FString();
}

bool URigVMRuntimeAsset::SetVariableMetadataValue(const FName& InName, const FName& InKey, const FString& InValue)
{
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, Variable.Name);
		RemoveMemberVariable(InName);

		FRigVMPropertyDescription Description = UE::RigVM::Private::MakeRebuildDescription(Variable, MoveTemp(PriorMetaData));
		Description.MetaData.FindOrAdd(InKey) = InValue;

		Variables.AddProperties({Description});

		// Restore original index
		if (OriginalIndex != INDEX_NONE)
		{
			SetVariableIndex(Variable.Name, OriginalIndex);
		}

		return true;
	}
	return false;
}

bool URigVMRuntimeAsset::RemoveVariableMetadataValue(const FName& InName, const FName& InKey)
{
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, Variable.Name);
		RemoveMemberVariable(InName);

		FRigVMPropertyDescription Description = UE::RigVM::Private::MakeRebuildDescription(Variable, MoveTemp(PriorMetaData));
		Description.MetaData.Remove(InKey);

		Variables.AddProperties({Description});

		// Restore original index
		if (OriginalIndex != INDEX_NONE)
		{
			SetVariableIndex(Variable.Name, OriginalIndex);
		}

		return true;
	}
	return false;
}

bool URigVMRuntimeAsset::SetVariableExposeOnSpawn(const FName& InName, const bool bInExposeOnSpawn)
{
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, Variable.Name);
		RemoveMemberVariable(InName);
		Variable.bExposedOnSpawn = bInExposeOnSpawn;

		FRigVMPropertyDescription Description = UE::RigVM::Private::MakeRebuildDescription(Variable, MoveTemp(PriorMetaData));
		Variables.AddProperties({Description});

		// Restore original index
		if (OriginalIndex != INDEX_NONE)
		{
			SetVariableIndex(Variable.Name, OriginalIndex);
		}

		return true;
	}
	return false;
}

bool URigVMRuntimeAsset::SetVariableExposeToCinematics(const FName& InName, const bool bInExposeToCinematics)
{
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, Variable.Name);
		RemoveMemberVariable(InName);
		Variable.bExposeToCinematics = bInExposeToCinematics;

		FRigVMPropertyDescription Description = UE::RigVM::Private::MakeRebuildDescription(Variable, MoveTemp(PriorMetaData));
		Variables.AddProperties({Description});

		// Restore original index
		if (OriginalIndex != INDEX_NONE)
		{
			SetVariableIndex(Variable.Name, OriginalIndex);
		}

		return true;
	}
	return false;
}

bool URigVMRuntimeAsset::SetVariablePrivate(const FName& InName, const bool bInPrivate)
{
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, Variable.Name);
		RemoveMemberVariable(InName);
		Variable.bPrivate = bInPrivate;

		FRigVMPropertyDescription Description = UE::RigVM::Private::MakeRebuildDescription(Variable, MoveTemp(PriorMetaData));
		Variables.AddProperties({Description});

		// Restore original index
		if (OriginalIndex != INDEX_NONE)
		{
			SetVariableIndex(Variable.Name, OriginalIndex);
		}

		return true;
	}
	return false;
}

bool URigVMRuntimeAsset::SetVariablePublic(const FName& InName, const bool bIsPublic)
{
	FRigVMGraphVariableDescription Variable = FindAssetVariable(InName);
	if (!Variable.Name.IsNone())
	{
		// Store original index before removal
		const int32 OriginalIndex = GetVariableIndex(InName);

		TMap<FName, FString> PriorMetaData = UE::RigVM::Private::GetVariableMetaData(Variables, InName);

		FRigVMAssetVariablesChangeScope VariablesChangeScope(this, Variable.Name);
		RemoveMemberVariable(InName);
		Variable.bPublic = bIsPublic;

		FRigVMPropertyDescription Description = UE::RigVM::Private::MakeRebuildDescription(Variable, MoveTemp(PriorMetaData));
		Variables.AddProperties({Description});

		// Restore original index
		if (OriginalIndex != INDEX_NONE)
		{
			SetVariableIndex(Variable.Name, OriginalIndex);
		}

		return true;
	}
	return false;
}

FName URigVMRuntimeAsset::AddHostMemberVariableFromExternal(FRigVMExternalVariable InVariableToCreate, FString InDefaultValue)
{
	FString CPPType;
	UObject* CPPTypeObject = nullptr;
	RigVMTypeUtils::CPPTypeFromExternalVariable(InVariableToCreate, CPPType, &CPPTypeObject);
	if (!UE::RigVM::Private::IsSupportedVariableType(CPPType, CPPTypeObject))
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(FString::Printf(TEXT("Cannot create the variable '%s'. The type '%s' is not supported."), *InVariableToCreate.GetName().ToString(), *InVariableToCreate.GetExtendedCPPType().ToString()));
		return NAME_None;
	}

	FRigVMAssetVariablesChangeScope VariablesChangeScope(this, InVariableToCreate.GetName());
	Modify();
	
	TSet<FName> ExistingPropertyNames;
	for (int32 PropertyIndex = 0; PropertyIndex < Variables.Num(); PropertyIndex++)
	{
		ExistingPropertyNames.Add(Variables.GetProperty(PropertyIndex)->GetFName());
	}

	FString VariableName = InVariableToCreate.GetName().ToString();
	FRigVMPropertyDescription::SanitizeName(VariableName, true);

	FString BaseName = VariableName;
	int32 SuffixIndex = 1;

	// A name already ending in _<number> counts on from that number, so Var_1 yields Var_2.
	FString NameBeforeTrailingNumber;
	FString TrailingNumber;
	const bool bEndsInNumber = VariableName.Split(TEXT("_"), &NameBeforeTrailingNumber, &TrailingNumber, ESearchCase::CaseSensitive, ESearchDir::FromEnd)
		&& !NameBeforeTrailingNumber.IsEmpty()
		&& TrailingNumber.IsNumeric();
	if (bEndsInNumber)
	{
		BaseName = NameBeforeTrailingNumber;
		SuffixIndex = FCString::Atoi(*TrailingNumber) + 1;
	}

	// Compare in the bag's name space, so two names differing only by a space cannot land on one property.
	while (ExistingPropertyNames.Contains(FInstancedPropertyBag::SanitizePropertyName(VariableName)))
	{
		VariableName = FString::Printf(TEXT("%s_%d"), *BaseName, SuffixIndex++);
		FRigVMPropertyDescription::SanitizeName(VariableName, true);
	}

	FRigVMPropertyDescription Description(*VariableName, CPPType, CPPTypeObject, InDefaultValue, true);
	Description.Guid = InVariableToCreate.GetGuid();
	// CPF_Interp is deliberately not set here: it is what drives Expose to Cinematics, and an
	// external variable carries no such flag. Callers that know the intended value follow this
	// with SetVariableExposeToCinematics.
	Description.PropertyFlags = CPF_Edit | CPF_BlueprintVisible | CPF_DisableEditOnInstance;
	if (InVariableToCreate.IsPublic())
	{
		Description.PropertyFlags &= ~CPF_DisableEditOnInstance;
	}
	else
	{
		Description.PropertyFlags |= CPF_DisableEditOnInstance;
	}

	// If the caller passed a Guid that is already in use by another property in this
	// bag (e.g. duplicate-paste of a variable carries the source's Guid forward), regenerate it.
	// Two descs sharing a Guid corrupt tagged-property load via the PropertyGuid name-redirect at
	// UStruct::SerializeVersionedTaggedProperties — the second tag's name gets rewritten to the first
	// matching property's name and the second variable's payload silently overwrites the first.
	if (Description.Guid.IsValid())
	{
		if (const UPropertyBag* BagStruct = Variables.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& ExistingDesc : BagStruct->GetPropertyDescs())
			{
				if (ExistingDesc.ID == Description.Guid)
				{
					// Reaching this branch IS the bug we want surfaced: a caller fed us a Guid
					// already used by another variable in this bag. Unconditional ensure breaks
					// in dev builds; the warning surfaces in shipping logs.
					ensureMsgf(false, TEXT("AddHostMemberVariableFromExternal: incoming variable '%s' shared Guid %s with existing variable '%s'; regenerating Guid."),
						*VariableName, *Description.Guid.ToString(), *ExistingDesc.Name.ToString());
					UE_LOGF(LogRigVM, Warning,
						"AddHostMemberVariableFromExternal: incoming variable '%ls' shared Guid %ls with existing variable '%ls'; regenerating Guid.",
						*VariableName, *Description.Guid.ToString(), *ExistingDesc.Name.ToString());
					Description.Guid = FGuid::NewGuid();
					break;
				}
			}
		}
	}
	else
	{
		Description.Guid = FGuid::NewGuid();
	}

	int32 OldNumVariables = Variables.Num();

	Variables.AddProperties({Description});
	if (Variables.Num() == OldNumVariables)
	{
		UE_LOGF(LogRigVM, Warning,
			"AddHostMemberVariableFromExternal: the property bag did not take variable '%ls'.",
			*VariableName);
		return NAME_None;
	}

	return Description.Name;
}

#endif

void URigVMRuntimeAsset::UpdateSupportedEventNames()
{
	SupportedEventNames.Empty();
	if (VM)
	{
		SupportedEventNames = VM->GetEntryNames();
	}
}

TArray<UObject*> URigVMRuntimeAsset::GetArchetypeInstances(bool bIncludeDerivedClass) const
{
	UE::TScopeLock ArchetypeInstancesLock(ArchetypeInstancesMutex);

	ArchetypeInstances = ArchetypeInstances.FilterByPredicate([](TWeakObjectPtr<UObject> Instance)
		{
			return Instance.IsValid() && !Instance->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed | RF_MirroredGarbage);
		});
	TArray<UObject*> RawPtrs;
	Algo::Transform(ArchetypeInstances, RawPtrs, [](TWeakObjectPtr<UObject> Instance){ return Instance.Get(); });
	return RawPtrs;
}

URigVMHost* URigVMRuntimeAsset::InstantiateObject(UObject* InOuter, FName InName, EObjectFlags InFlags) 
{
	URigVMHost* Host = NewObject<URigVMHost>(InOuter, GetRigVMHostClass(), InName, InFlags);
	Host->GeneratedBy = TScriptInterface<IRigVMRuntimeAssetInterface>(this);
	InitializeInstance(Host);
	return Host;
}

bool URigVMRuntimeAsset::InitializeInstance(URigVMHost* InInstance)
{
	if (ensure(InInstance->GeneratedBy == this))
	{
		UE::TScopeLock EvaluateLock(InInstance->GetEvaluateMutex());
		InInstance->PostInitInstanceIfRequired();
		InInstance->Variables = Variables;
		InInstance->VM = VM;

		FRigVMExtendedExecuteContext& Context = InInstance->GetRigVMExtendedExecuteContext();
		{
			// update the VM's external variables
			TArray<FRigVMExternalVariable> ExternalVariables = InInstance->GetExternalVariables();
			VM->SetExternalVariableDefs(ExternalVariables);
			VM->SetExternalVariablesInstanceData(Context, ExternalVariables);
		}
		VM->InitializeInstance(Context);
		VM->Initialize(Context);
		InInstance->DrawContainer = DrawContainer;
		InInstance->VMRuntimeSettings = RuntimeSettings;

		// UpdateVMSettings() pushes VMRuntimeSettings into the execute context (needed at runtime too) and, under WITH_EDITOR, installs
		// the LogFunction. Without it the editor context's RuntimeSettings.LogFunction stays uninstalled, so
		// FRigVMExecuteContext::Log() falls through to a plain UE_LOG and Print/Report messages never become
		// per-node notes in the editor. UpdateVMSettings() already guards the editor-only work internally.
		InInstance->UpdateVMSettings();

		// Register only after the instance is fully initialized so concurrent
		// readers of ArchetypeInstances never observe a partially-bound host.
		//
		// ArchetypeInstancesMutex is what makes the registration itself safe. The EvaluateMutex taken at
		// the top of this function cannot do it: that one belongs to the instance being constructed, so
		// every thread takes a different, uncontended lock and it orders nothing between separate
		// instances.
		{
			UE::TScopeLock ArchetypeInstancesLock(ArchetypeInstancesMutex);
			ArchetypeInstances.AddUnique(InInstance);
		}
		return true;
	}
	return false;
}

bool URigVMRuntimeAsset::InitializeVariables(URigVMHost* InInstance)
{
	if (ensure(InInstance->GeneratedBy == this))
	{
		UE::TScopeLock EvaluateLock(InInstance->GetEvaluateMutex());
		InInstance->Variables = Variables;
		return true;
	}
	return false;
}

#if WITH_EDITOR
FRigVMAssetVariablesChangeScope::FRigVMAssetVariablesChangeScope(URigVMRuntimeAsset* InAsset, const FName InVariableName)
	: VariableName(InVariableName)
	, Asset(nullptr)
{
	if (InAsset && !InAsset->bIsModifyingVariables)
	{
		Asset = InAsset;
		Asset->bIsModifyingVariables = true;
		Asset->OnPreVariablesChangedDelegate.Broadcast(InVariableName);
	}
}

FRigVMAssetVariablesChangeScope::~FRigVMAssetVariablesChangeScope()
{
	if (Asset)
	{
		Asset->bIsModifyingVariables = false;
		Asset->OnPostVariablesChangedDelegate.Broadcast(VariableName);
	}
}
#endif

