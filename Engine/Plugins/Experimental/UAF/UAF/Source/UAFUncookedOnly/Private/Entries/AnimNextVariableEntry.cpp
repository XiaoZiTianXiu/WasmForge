// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Entries/AnimNextVariableEntry.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "Logging/StructuredLog.h"
#include "Misc/StringBuilder.h"
#include "Module/AnimNextModule.h"
#include "UObject/FortniteReleaseBranchCustomObjectVersion.h"
#include "Variables/AnimNextUniversalObjectLocatorBindingData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextVariableEntry)

const FLazyName IUAFRigVMVariableInterface::ValueName("Value");

UAnimNextVariableEntry::UAnimNextVariableEntry()
{
	Guid = FGuid::NewGuid();
}

FAnimNextParamType UAnimNextVariableEntry::GetExportType() const
{
	return GetType();
}

FName UAnimNextVariableEntry::GetExportName() const
{
	return GetVariableName();
}

EUAFVariableScope UAnimNextVariableEntry::GetVariableScope() const
{
	return Scope;
}

bool UAnimNextVariableEntry::SetVariableScope(EUAFVariableScope InScope, bool bSetupUndoRedo)
{
	using namespace UE::UAF::UncookedOnly;

	if(Scope == InScope)
	{
		return true;
	}

	if(Binding.BindingData.IsValid() && InScope != EUAFVariableScope::Input)
	{
		UE_LOGFMT(LogAnimation, Warning, "UAnimNextVariableEntry::SetVariableScope: variable '{0}' has a binding and can only be Input scope; clear the binding before changing scope.", ParameterName);
		return false;
	}

	const UUAFRigVMAssetEditorData* EditorData = GetTypedOuter<UUAFRigVMAssetEditorData>();
	if(EditorData == nullptr || !EditorData->CanDeclareVariableScope(InScope))
	{
		UE_LOGFMT(LogAnimation, Warning, "UAnimNextVariableEntry::SetVariableScope: Scope '{0}' is not allowed on asset type '{1}' (variable '{2}')",
			UEnum::GetValueAsString(InScope), EditorData ? EditorData->GetOuter()->GetClass()->GetName() : FString(TEXT("unknown")), ParameterName);
		return false;
	}

	if(bSetupUndoRedo)
	{
		Modify();
	}

	Scope = InScope;

	BroadcastModified(EAnimNextEditorDataNotifType::EntryAccessSpecifierChanged);
	return true;
}

FAnimNextParamType UAnimNextVariableEntry::GetType() const
{
	return Type;
}

FName UAnimNextVariableEntry::GetEntryName() const
{
	return ParameterName;
}

bool UAnimNextVariableEntry::SetType(const FAnimNextParamType& InType, bool bSetupUndoRedo)
{
	if(bSetupUndoRedo)
	{
		Modify();
	}

	Type = InType;

	DefaultValue.Reset();
	DefaultValue.AddProperties({ FPropertyBagPropertyDesc(IUAFRigVMVariableInterface::ValueName, Type.GetContainerType(), Type.GetValueType(), Type.GetValueTypeObject()) });

	BroadcastModified(EAnimNextEditorDataNotifType::VariableTypeChanged);

	return true;
}

bool UAnimNextVariableEntry::SetDefaultValue(TConstArrayView<uint8> InValue, bool bSetupUndoRedo)
{
	check(!InValue.IsEmpty());

	if(bSetupUndoRedo)
	{
		Modify();
	}

	const FPropertyBagPropertyDesc* Desc = DefaultValue.FindPropertyDescByName(IUAFRigVMVariableInterface::ValueName);
	if(Desc == nullptr)
	{
		UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::SetDefaultValue: Could not find default value in property bag");
		return false;
	}

	check(Desc->CachedProperty);
	if(Desc->CachedProperty->GetElementSize() != InValue.Num())
	{
		UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::SetDefaultValue: Mismatched buffer sizes");
		return false;
	}

	uint8* DestPtr = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(DefaultValue.GetMutableValue().GetMemory());
	const uint8* SrcPtr = InValue.GetData();
	Desc->CachedProperty->CopyCompleteValue(DestPtr, SrcPtr);

	BroadcastModified(EAnimNextEditorDataNotifType::VariableDefaultValueChanged);

	return true;
}

bool UAnimNextVariableEntry::SetDefaultValueFromString(const FString& InDefaultValue, bool bSetupUndoRedo)
{
	if(bSetupUndoRedo)
	{
		Modify();
	}

	if(DefaultValue.SetValueSerializedString(IUAFRigVMVariableInterface::ValueName, InDefaultValue) != EPropertyBagResult::Success)
	{
		UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::SetDefaultValueFromString: Could not set value from string");
		return false;
	}

	BroadcastModified(EAnimNextEditorDataNotifType::VariableDefaultValueChanged);

	return true;
}

FName UAnimNextVariableEntry::GetVariableName() const
{
	return ParameterName;
}

void UAnimNextVariableEntry::SetVariableName(FName InName, bool bSetupUndoRedo)
{
	SetEntryName(InName, bSetupUndoRedo);
}

const FInstancedPropertyBag& UAnimNextVariableEntry::GetPropertyBag() const
{
	return DefaultValue;
}

bool UAnimNextVariableEntry::GetDefaultValue(const FProperty*& OutProperty, TConstArrayView<uint8>& OutValue) const
{
	const FPropertyBagPropertyDesc* Desc = DefaultValue.FindPropertyDescByName(IUAFRigVMVariableInterface::ValueName);
	if(Desc == nullptr)
	{
		UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::GetDefaultValue: Could not find default value in property bag");
		return false;
	}

	check(Desc->CachedProperty);
	OutProperty = Desc->CachedProperty;
	const uint8* ValuePtr = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(DefaultValue.GetValue().GetMemory());
	OutValue = TConstArrayView<uint8>(ValuePtr, Desc->CachedProperty->GetElementSize());
	return true;
}

bool UAnimNextVariableEntry::GetDefaultValueString(FString& OutValueString) const
{
	const FPropertyBagPropertyDesc* Desc = DefaultValue.FindPropertyDescByName(IUAFRigVMVariableInterface::ValueName);
	if(Desc == nullptr)
	{
		UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::GetDefaultValueString: Could not find default value in property bag");
		return false;
	}

	check(Desc->CachedProperty);
	Desc->CachedProperty->ExportTextItem_InContainer(OutValueString, DefaultValue.GetValue().GetMemory(), nullptr, nullptr, 0);

	return true;
}

void UAnimNextVariableEntry::SetBindingType(UScriptStruct* InBindingTypeStruct, bool bSetupUndoRedo)
{
	check(InBindingTypeStruct == nullptr || InBindingTypeStruct->IsChildOf(FAnimNextVariableBindingData::StaticStruct()));

	// A binding may only exist on an Input-scope variable (a bound variable is an external input).
	if(InBindingTypeStruct != nullptr && Scope != EUAFVariableScope::Input)
	{
		UE_LOGFMT(LogAnimation, Warning, "UAnimNextVariableEntry::SetBindingType: variable '{0}' must be Input scope before it can be bound.", ParameterName);
		return;
	}

	if(bSetupUndoRedo)
	{
		Modify();
	}

	if(InBindingTypeStruct)
	{
		Binding.BindingData.InitializeAsScriptStruct(InBindingTypeStruct);
	}
	else
	{
		Binding.BindingData.Reset();
	}

	BroadcastModified(EAnimNextEditorDataNotifType::VariableBindingChanged);
}

void UAnimNextVariableEntry::SetBinding(TInstancedStruct<FAnimNextVariableBindingData>&& InBinding, bool bSetupUndoRedo)
{
	// A binding may only exist on an Input-scope variable (a bound variable is an external input).
	if(InBinding.IsValid() && Scope != EUAFVariableScope::Input)
	{
		UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::SetBinding: variable '{0}' must be Input scope before it can be bound.", ParameterName);
		return;
	}

	if(bSetupUndoRedo)
	{
		Modify();
	}

	Binding.BindingData = MoveTemp(InBinding);

	BroadcastModified(EAnimNextEditorDataNotifType::VariableBindingChanged);
}

TConstStructView<FAnimNextVariableBindingData> UAnimNextVariableEntry::GetBinding() const
{
	return Binding.BindingData;
}

FStringView UAnimNextVariableEntry::GetVariableCategory() const
{
	return Category;
}

void UAnimNextVariableEntry::SetVariableCategory(FStringView InCategoryName, bool bSetupUndoRedo)
{
	if(bSetupUndoRedo)
	{
		Modify();
	}

	Category = InCategoryName;
	
	BroadcastModified(EAnimNextEditorDataNotifType::VariableCategoryChanged);
}

void UAnimNextVariableEntry::SetEntryName(FName InName, bool bSetupUndoRedo)
{
	if(bSetupUndoRedo)
	{
		Modify();
	}

	ParameterName = InName;
	BroadcastModified(EAnimNextEditorDataNotifType::EntryRenamed);
}

FText UAnimNextVariableEntry::GetDisplayName() const
{
	return FText::FromName(ParameterName);
}

FText UAnimNextVariableEntry::GetDisplayNameTooltip() const
{
	return FText::FromString(Comment);
}

void UAnimNextVariableEntry::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	Ar.UsingCustomVersion(FFortniteReleaseBranchCustomObjectVersion::GUID);

	if (Ar.IsLoading())
	{
		if (GetLinkerCustomVersion(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::AnimNextModuleRefactor)
		{
			// Add a property for this type
			DefaultValue.Reset();
			DefaultValue.AddProperties({ FPropertyBagPropertyDesc(IUAFRigVMVariableInterface::ValueName, Type.GetContainerType(), Type.GetValueType(), Type.GetValueTypeObject()) });

			// Copy any default value from the module's defaults, if found
			UUAFRigVMAsset* Asset = GetTypedOuter<UUAFRigVMAsset>();
			FString FullName = Asset->GetPathName() + TEXT(":") + GetVariableName().ToString();
			const FPropertyBagPropertyDesc* OldDesc = Asset->VariableDefaults.GetPropertyBagStruct() ? Asset->VariableDefaults.GetPropertyBagStruct()->FindPropertyDescByName(*FullName) : nullptr;
			const FPropertyBagPropertyDesc* NewDesc = DefaultValue.GetPropertyBagStruct() ? DefaultValue.GetPropertyBagStruct()->FindPropertyDescByName(IUAFRigVMVariableInterface::ValueName) : nullptr;
			if (OldDesc && NewDesc)
			{
				const void* OldValue = OldDesc->CachedProperty->ContainerPtrToValuePtr<void>(Asset->VariableDefaults.GetValue().GetMemory());
				void* NewValue = NewDesc->CachedProperty->ContainerPtrToValuePtr<void>(DefaultValue.GetMutableValue().GetMemory());
				NewDesc->CachedProperty->CopyCompleteValue(NewValue, OldValue);
			}
		}

		if (!Ar.IsTransacting() && GetLinkerCustomVersion(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::UAFVariablesGuid)
		{
			// Seeded from the entry path: the Guid becomes the compiled variable bag property ID, and a random
			// value would change the asset's saved bytes on every load until it is resaved.
			Guid = FGuid::NewDeterministicGuid(WriteToString<256>(GetPathName(), TEXTVIEW("|UAFVariableGuid")));
		}

		// Older assets stored bindings on any scope: a real binding promotes the variable to
		// Input; an empty placeholder drops.
		if (Ar.CustomVer(FFortniteReleaseBranchCustomObjectVersion::GUID) < FFortniteReleaseBranchCustomObjectVersion::UAFVariableScopeAdded)
		{
			UUAFRigVMAssetEditorData* EditorData = GetTypedOuter<UUAFRigVMAssetEditorData>();
			const bool bCanDeclareInput = EditorData->CanDeclareVariableScope(EUAFVariableScope::Input);

			if (!Binding.IsValid())
			{
				Binding.BindingData.Reset();
			}
			else if (bCanDeclareInput)
			{
				Scope = EUAFVariableScope::Input;
			}
			else
			{
				UE_LOGFMT(LogAnimation, Warning, "Variable '{0}' on asset type '{1}' has a binding, but this asset type cannot declare Input-scope variables. The asset will not compile until the binding is cleared or the variable is moved to an asset that supports Input variables.",
					GetVariableName(), EditorData->GetClass()->GetName());
			}
		}
	}
}

void UAnimNextVariableEntry::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);

	if (!bDuplicateForPIE)
	{
		Guid = FGuid::NewGuid();
	}
}

#if WITH_EDITOR

void UAnimNextVariableEntry::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if(PropertyChangedEvent.Property && PropertyChangedEvent.Property->GetName() == GET_MEMBER_NAME_CHECKED(UAnimNextVariableEntry, Type))
	{
		SetType(Type);
	}
	else if(PropertyChangedEvent.Property && PropertyChangedEvent.Property->GetName() == GET_MEMBER_NAME_CHECKED(UAnimNextVariableEntry, Scope))
	{
		// Authored state stands as edited - an illegal scope is reported at compile, never rewritten here.
		BroadcastModified(EAnimNextEditorDataNotifType::EntryAccessSpecifierChanged);
	}
	else if(PropertyChangedEvent.Property && PropertyChangedEvent.MemberProperty && PropertyChangedEvent.MemberProperty->GetName() == GET_MEMBER_NAME_CHECKED(UAnimNextVariableEntry, Binding))
	{
		BroadcastModified(EAnimNextEditorDataNotifType::VariableBindingChanged);
	}
	else
	{
		// Call super to broadcast general changed event
		Super::PostEditChangeProperty(PropertyChangedEvent);
	}
}

#endif
