// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFBindableCustomizationUtils.h"

#include "AnimNextRigVMAsset.h"
#include "IPropertyTypeCustomization.h"
#include "IPropertyUtilities.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "Modules/ModuleManager.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"
#include "PropertyBindingPath.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Settings/UAFEditorProjectSettings.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/VariablePickerArgs.h"
#include "Workspace/AnimNextWorkspaceFactory.h"

namespace UE::UAF::Editor
{

void FBindableCustomizationUtils::GatherContextObjects(
	const TSharedPtr<IPropertyHandle>& InPropertyHandle,
	const TSharedPtr<IPropertyUtilities>& InPropertyUtilities,
	TArray<TWeakObjectPtr<UObject>>& OutObjects)
{
	if (InPropertyUtilities.IsValid())
	{
		OutObjects = InPropertyUtilities->GetSelectedObjects();
	}

	// When the host supplies no property utilities, resolve the owning asset from the handle's outer objects instead.
	if (OutObjects.IsEmpty() && InPropertyHandle.IsValid())
	{
		TArray<UObject*> OuterObjects;
		InPropertyHandle->GetOuterObjects(OuterObjects);
		for (UObject* OuterObject : OuterObjects)
		{
			OutObjects.Add(OuterObject);
		}
	}
}

UUAFRigVMAsset* FBindableCustomizationUtils::ResolveCurrentAsset(TConstArrayView<TWeakObjectPtr<UObject>> InObjects)
{
	for (const TWeakObjectPtr<UObject>& WeakObject : InObjects)
	{
		if (UObject* Object = WeakObject.Get())
		{
			if (UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(Object))
			{
				return Asset;
			}
			if (UUAFRigVMAsset* Asset = Object->GetTypedOuter<UUAFRigVMAsset>())
			{
				return Asset;
			}
		}
	}
	return nullptr;
}

void FBindableCustomizationUtils::CollectContextFilterAssets(TConstArrayView<TWeakObjectPtr<UObject>> InObjects, TArray<TWeakObjectPtr<const UUAFRigVMAsset>>& OutAssets)
{
	OutAssets.Reset();

	for (const TWeakObjectPtr<UObject>& WeakObject : InObjects)
	{
		UObject* Object = WeakObject.Get();
		if (!Object)
		{
			continue;
		}

		if (UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(Object))
		{
			OutAssets.AddUnique(Asset);
		}

		if (UUAFRigVMAsset* OuterAsset = Object->GetTypedOuter<UUAFRigVMAsset>())
		{
			OutAssets.AddUnique(OuterAsset);
		}
	}

	TArray<TWeakObjectPtr<const UUAFRigVMAsset>> ReferencedAssets;
	for (const TWeakObjectPtr<const UUAFRigVMAsset>& WeakAsset : OutAssets)
	{
		if (const UUAFRigVMAsset* Asset = WeakAsset.Get())
		{
			for (const UUAFRigVMAsset* Referenced : Asset->GetReferencedVariableAssets())
			{
				ReferencedAssets.Add(Referenced);
			}
		}
	}

	for (const TWeakObjectPtr<const UUAFRigVMAsset>& ReferencedAsset : ReferencedAssets)
	{
		OutAssets.AddUnique(ReferencedAsset);
	}
}

FString FBindableCustomizationUtils::GetSubPropertyDisplayPath(const FAnimNextVariableReference& InVariable, const FPropertyBindingPath& InPath)
{
	const FAnimNextParamType VariableType = UncookedOnly::FUtils::FindVariableType(InVariable);
	if (const UScriptStruct* VariableStruct = Cast<UScriptStruct>(VariableType.GetValueTypeObject()))
	{
		TArray<FPropertyBindingPathIndirection, TInlineAllocator<16>> Indirections;
		if (InPath.ResolveIndirections(VariableStruct, Indirections, nullptr, true))
		{
			TArray<FString, TInlineAllocator<16>> Segments;
			for (const FPropertyBindingPathIndirection& Indirection : Indirections)
			{
				if (const FProperty* Property = Indirection.GetProperty())
				{
					Segments.Add(Property->GetAuthoredName());
				}
			}
			return FString::Join(Segments, TEXT("."));
		}
	}
	return InPath.ToString();
}

bool FBindableCustomizationUtils::IsCoercionWarning(const FAnimNextParamType& InSourceType, const FAnimNextParamType& InTargetType)
{
	return InSourceType.IsValid() && InTargetType.IsValid()
		&& FParamUtils::GetCompatibility(InTargetType, InSourceType).Compatibility == EParamCompatibility::Incompatible_DataLoss
		&& !GetDefault<UUAFEditorProjectSettings>()->IsCoercionWarningExcluded(InTargetType.GetValueType(), InSourceType.GetValueType());
}

void FBindableCustomizationUtils::ConfigureContextFilter(
	FVariablePickerArgs& OutArgs,
	const TSharedRef<IPropertyTypeCustomization>& InOwner,
	const TArray<TWeakObjectPtr<const UUAFRigVMAsset>>& InAssets,
	bool& bInOutIsContextSensitive,
	EAnimNextExportedVariableFlags InExcludedFlags)
{
	if (InAssets.IsEmpty())
	{
		OutArgs.FlagExclusionFilter |= InExcludedFlags;
		return;
	}
	OutArgs.OnIsContextSensitive = FOnIsContextSensitive::CreateSPLambda(InOwner, [&bInOutIsContextSensitive]()
	{
		return bInOutIsContextSensitive;
	});
	OutArgs.OnContextSensitivityChanged = FOnContextSensitivityChanged::CreateSPLambda(InOwner, [&bInOutIsContextSensitive](bool bInIsContextSensitive)
	{
		bInOutIsContextSensitive = bInIsContextSensitive;
	});
	OutArgs.OnGetIncludeExcludeFilter = FOnGetIncludeExcludeFilter::CreateSPLambda(InOwner, [&bInOutIsContextSensitive, &InAssets, InExcludedFlags](EAnimNextExportedVariableFlags& OutInclude, EAnimNextExportedVariableFlags& OutExclude)
	{
		OutInclude = (bInOutIsContextSensitive && !InAssets.IsEmpty())
			? EAnimNextExportedVariableFlags::Declared : EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public;
		OutExclude = EAnimNextExportedVariableFlags::Referenced | InExcludedFlags;
	});
	const FOnFilterVariable AdditionalFilter = OutArgs.OnFilterVariable;
	OutArgs.OnFilterVariable = FOnFilterVariable::CreateSPLambda(InOwner, [&bInOutIsContextSensitive, &InAssets, AdditionalFilter](const FAnimNextSoftVariableReference& InReference)
	{
		if (AdditionalFilter.IsBound() && AdditionalFilter.Execute(InReference) == EFilterVariableResult::Exclude)
		{
			return EFilterVariableResult::Exclude;
		}
		if (!bInOutIsContextSensitive || InAssets.IsEmpty())
		{
			return EFilterVariableResult::Include;
		}
		return IsVariableOwnedByAssets(InReference, InAssets) ? EFilterVariableResult::Include : EFilterVariableResult::Exclude;
	});
}

TSharedPtr<Workspace::IWorkspaceEditor> FBindableCustomizationUtils::GetWorkspaceEditor(
	const UObject* InAsset,
	const TWeakPtr<Workspace::IWorkspaceEditor>& InWorkspaceEditor)
{
	if (TSharedPtr<Workspace::IWorkspaceEditor> Editor = InWorkspaceEditor.Pin())
	{
		return Editor;
	}
	if (InAsset != nullptr)
	{
		Workspace::IWorkspaceEditorModule& Module = FModuleManager::LoadModuleChecked<Workspace::IWorkspaceEditorModule>("WorkspaceEditor");
		if (Workspace::IWorkspaceEditor* Editor = Module.OpenWorkspaceForObject(const_cast<UObject*>(InAsset), Workspace::EOpenWorkspaceMethod::Default, UAnimNextWorkspaceFactory::StaticClass()))
		{
			return StaticCastSharedPtr<Workspace::IWorkspaceEditor>(Editor->AsShared().ToSharedPtr());
		}
	}
	return nullptr;
}

void FBindableCustomizationUtils::ApplyBindingEdit(
	const TSharedPtr<IPropertyHandle>& InHandle,
	const FText& InTransactionText,
	TFunctionRef<void()> InPrepare,
	TFunctionRef<void(void*)> InMutation)
{
	const FScopedTransaction Transaction(InTransactionText);
	InPrepare();
	InHandle->NotifyPreChange();
	InHandle->EnumerateRawData([&InMutation](void* InData, int32, int32)
	{
		if (InData != nullptr)
		{
			InMutation(InData);
		}
		return true;
	});
	InHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
}

} // namespace UE::UAF::Editor
