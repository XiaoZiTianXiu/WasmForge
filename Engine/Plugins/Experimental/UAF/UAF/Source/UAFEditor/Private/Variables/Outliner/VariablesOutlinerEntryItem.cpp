// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariablesOutlinerEntryItem.h"

#include "ISceneOutliner.h"
#include "SceneOutlinerStandaloneTypes.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "EditorUtils.h"
#include "ScopedTransaction.h"
#include "UncookedOnlyUtils.h"
#include "Entries/AnimNextRigVMAssetEntry.h"
#include "UObject/Package.h"
#include "Widgets/Views/SListView.h"
#include "Common/Outliner/OutlinerDragDropOps.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFNativeInputVariables.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Widgets/Images/SImage.h"

#define LOCTEXT_NAMESPACE "VariablesOutlinerTreeItem"

namespace UE::UAF::Editor
{

const FSceneOutlinerTreeItemType FVariablesOutlinerEntryItem::Type(&FOutlinerEntryItem::Type);

FVariablesOutlinerEntryItem::FVariablesOutlinerEntryItem(const FVariablesOutlinerEntryItem::FItemData& InItemData)
: FOutlinerEntryItem(FVariablesOutlinerEntryItem::Type, { InItemData.Entry ? InItemData.Entry ->GetTypedOuter<UUAFRigVMAsset>() : nullptr, InItemData.SortValue })
	, WeakEntry(InItemData.Entry)
	, PropertyPath(InItemData.Property)
	, bStructOwner(InItemData.Property != nullptr)
{
}

bool FVariablesOutlinerEntryItem::IsValid() const
{
	return WeakEntry.Get() != nullptr || PropertyPath.Get() != nullptr;
}

FSceneOutlinerTreeItemID FVariablesOutlinerEntryItem::GetID() const
{
	if (UAnimNextVariableEntry* Entry = WeakEntry.Get())
	{
		return HashCombine(GetTypeHash(Entry), GetTypeHash(WeakSharedVariablesEntry.Get()));
	}
	else
	{
		return HashCombine(GetTypeHash(PropertyPath), GetTypeHash(WeakSharedVariablesEntry.Get()));
	}
}

FName FVariablesOutlinerEntryItem::GetEntryName() const
{
	if (const UAnimNextVariableEntry* Entry = WeakEntry.Get())
	{
		return Entry->GetEntryName();
	}

	return NAME_None;
}

FGuid FVariablesOutlinerEntryItem::GetEntryGuid() const
{
	if (const UAnimNextVariableEntry* Entry = WeakEntry.Get())
	{
		return Entry->GetGuid();
	}

	return FGuid();
}

FString FVariablesOutlinerEntryItem::GetDisplayString() const
{
	if(UUAFRigVMAssetEntry* Entry = WeakEntry.Get())
	{
		return Entry->GetDisplayName().ToString();
	}
	else if (const FProperty* Property = PropertyPath.Get())
	{
		return Property->GetName();
	}

	return FString();
}

FString FVariablesOutlinerEntryItem::GetPackageName() const
{
	if(UUAFRigVMAssetEntry* Entry = WeakEntry.Get())
	{
		return Entry->GetPackage()->GetName();
	}
	else if (const FProperty* Property = PropertyPath.Get())
	{
		const UObject* Owner = Property->GetOwner<UObject>();
		const UPackage* Package = Owner ? Owner->GetPackage() : nullptr;
		if (Package != nullptr)
		{
			return Package->GetName();
		}
	}
	
	return ISceneOutlinerTreeItem::GetPackageName();
}

TSharedRef<SWidget> FVariablesOutlinerEntryItem::GenerateLabelWidget(ISceneOutliner& Outliner, const STableRow<FSceneOutlinerTreeItemPtr>& InRow)
{
	return
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			FOutlinerEntryItem::GenerateLabelWidget(Outliner, InRow)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 2.0f, 0.0f, 2.0f)
		[
			SNew(SBox)
			.WidthOverride(15.0f)
			.HeightOverride(15.0f)
			[
				SNew(SImage)
				.Visibility_Lambda([WeakEntryRef = WeakEntry]()
				{
					const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(WeakEntryRef.Get());
					return Variable && !Variable->GetType().IsValid() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.Image(FAppStyle::Get().GetBrush("Icons.ErrorWithColor"))
				.ToolTipText_Lambda([WeakEntryRef = WeakEntry]() -> FText
				{
					const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(WeakEntryRef.Get());
					if(!Variable)
					{
						return FText::GetEmpty();
					}
					return FText::Format(LOCTEXT("InvalidTypeTooltipFmt", "Variable '{0}' has an invalid type. Pick a new type to restore it."), FText::FromName(Variable->GetVariableName()));
				})
			]
		];
}

void FVariablesOutlinerEntryItem::Rename(const FText& InNewName) const
{
	if(UUAFRigVMAssetEntry* Entry = WeakEntry.Get())
	{
		FScopedTransaction Transaction(LOCTEXT("RenameVariable", "Rename variable"));
		const FName NewName = FName(*InNewName.ToString());
		UncookedOnly::FUtils::RenameVariable(CastChecked<UAnimNextVariableEntry>(Entry), NewName);
	}
}

bool FVariablesOutlinerEntryItem::ValidateName(const FText& InNewName, FText& OutErrorMessage) const
{
	return FUtils::IsValidParameterNameForEntry(WeakEntry.Get(), InNewName, OutErrorMessage);
}

EUAFVariableScope FVariablesOutlinerEntryItem::GetVariableScope() const
{
	if (const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(WeakEntry.Get()))
	{
		return Variable->GetVariableScope();
	}

	// Native struct members take their scope from the struct's base class
	if (const FProperty* Property = PropertyPath.Get())
	{
		if (const UScriptStruct* Struct = Cast<UScriptStruct>(Property->GetOwnerStruct()))
		{
			return IsNativeInputVariablesStruct(Struct) ? EUAFVariableScope::Input : EUAFVariableScope::Internal;
		}
	}

	return EUAFVariableScope::Local;
}

void FVariablesOutlinerEntryItem::SetVariableScope(EUAFVariableScope InScope) const
{
	UAnimNextVariableEntry* Entry = WeakEntry.Get();
	IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(Entry);
	if (Variable == nullptr || Variable->GetVariableScope() == InScope)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetVariableScopeTransaction", "Set Variable Scope"));
	Variable->SetVariableScope(InScope);
}

TConstArrayView<EUAFVariableScope> FVariablesOutlinerEntryItem::GetAllowedScopes() const
{
	if (const UAnimNextVariableEntry* Entry = WeakEntry.Get())
	{
		if (const UUAFRigVMAssetEditorData* EditorData = Entry->GetTypedOuter<UUAFRigVMAssetEditorData>())
		{
			return EditorData->GetAllowedVariableScopes();
		}
	}

	return {};
}

FText FVariablesOutlinerEntryItem::GetScopeRestrictionTooltip() const
{
	const UAnimNextVariableEntry* Entry = WeakEntry.Get();
	if (Entry != nullptr && Entry->GetBinding().IsValid())
	{
		return LOCTEXT("ScopeLockedByBindingTooltip", "This variable has a binding, which is only allowed on Input scope. Clear the binding to choose another scope.");
	}

	return FText::GetEmpty();
}

bool FVariablesOutlinerEntryItem::CanSetVariableScope() const
{
	return !IsReadOnly() && WeakEntry.IsValid() && GetAllowedScopes().Num() > 1;
}

FStringView FVariablesOutlinerEntryItem::GetCategoryPath() const
{
	if (UAnimNextVariableEntry* Entry = WeakEntry.Get())
	{
		return Entry->GetVariableCategory();
	}
	
	return FStringView();
}

bool FVariablesOutlinerEntryItem::IsReadOnly() const
{
	return !PropertyPath.IsPathToFieldEmpty() || WeakEntry.Get() == nullptr;
}
}

#undef LOCTEXT_NAMESPACE // "VariablesOutlinerTreeItem"
