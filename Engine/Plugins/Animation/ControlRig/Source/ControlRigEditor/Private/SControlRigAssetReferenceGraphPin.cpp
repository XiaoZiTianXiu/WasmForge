// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SControlRigAssetReferenceGraphPin.h"

#include "SControlRigAssetReferencePicker.h"
#include "DetailLayoutBuilder.h"
#include "PropertyCustomizationHelpers.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "ScopedTransaction.h"
#include "Layout/Margin.h"
#include "Misc/OutputDeviceNull.h"
#include "UObject/PropertyPortFlags.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ControlRigAssetReferenceGraphPin"

namespace
{
	// Inline combo width for the reference picker; sized to roughly match object/class default-value pins.
	constexpr float ControlRigReferencePinComboMinWidth = 120.0f;
}

void SControlRigAssetReferenceGraphPin::Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj)
{
	if (InGraphPinObj && InGraphPinObj->PinType.PinSubCategoryObject.Get() == FControlRigAssetStrongReference::StaticStruct())
	{
		bIsStrongReference = true;
	}

	SGraphPin::Construct(SGraphPin::FArguments(), InGraphPinObj);
}

FControlRigAssetSoftReference SControlRigAssetReferenceGraphPin::GetDisplayReference() const
{
	FControlRigAssetSoftReference Reference;

	if (!GraphPinObj)
	{
		return Reference;
	}

	const FString DefaultValueString = GraphPinObj->GetDefaultAsString();
	if (DefaultValueString.IsEmpty())
	{
		return Reference;
	}

	// Parse into a soft reference regardless of the pin's struct kind. The strong and soft structs
	// share member names, and soft-pointer text import only records the path -- it never resolves or
	// loads the asset -- so a strong-reference literal is shown without force-loading the rig just to
	// paint the pin. Evaluated live on every display query (cheap string parse) so the widget always
	// reflects the authoritative pin literal, including after undo/redo, paste, or external edits.
	FOutputDeviceNull NullOutput;
	FControlRigAssetSoftReference::StaticStruct()->ImportText(*DefaultValueString, &Reference, nullptr, PPF_SerializedAsImportText, &NullOutput, GraphPinObj->PinName.ToString());
	return Reference;
}

TSharedRef<SWidget> SControlRigAssetReferenceGraphPin::GetDefaultValueWidget()
{
	if (!GraphPinObj)
	{
		return SNullWidget::NullWidget;
	}

	return SNew(SHorizontalBox)
		.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.MinDesiredWidth(ControlRigReferencePinComboMinWidth)
			[
				SAssignNew(ComboButton, SComboButton)
				.OnGetMenuContent(this, &SControlRigAssetReferenceGraphPin::MakePickerMenu)
				.ContentPadding(FMargin(2.0f, 2.0f))
				.ToolTipText(this, &SControlRigAssetReferenceGraphPin::GetSelectedTooltip)
				.ButtonContent()
				[
					SNew(STextBlock)
					.Text(this, &SControlRigAssetReferenceGraphPin::GetSelectedDisplayName)
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			]
		]
		// "Use Selected" — adopt the Content Browser selection.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(2.0f, 0.0f, 0.0f, 0.0f)
		[
			PropertyCustomizationHelpers::MakeUseSelectedButton(FSimpleDelegate::CreateSP(this, &SControlRigAssetReferenceGraphPin::OnUseSelectedClicked))
		]
		// "Browse" — sync the Content Browser to the current reference.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			PropertyCustomizationHelpers::MakeBrowseButton(FSimpleDelegate::CreateSP(this, &SControlRigAssetReferenceGraphPin::OnBrowseClicked))
		];
}

TSharedRef<SWidget> SControlRigAssetReferenceGraphPin::MakePickerMenu()
{
	return SNew(SControlRigAssetReferencePicker)
		.OnSelectionChanged(this, &SControlRigAssetReferenceGraphPin::OnReferencePicked);
}

void SControlRigAssetReferenceGraphPin::OnReferencePicked(FControlRigAssetSoftReference InReference)
{
	if (!GraphPinObj)
	{
		return;
	}

	FString NewDefaultString;
	if (bIsStrongReference)
	{
		// Mirror the details customization: a strong-reference pin stores a resolved (loaded) reference.
		FControlRigAssetStrongReference Strong = InReference.LoadStrongReference();
		FControlRigAssetStrongReference::StaticStruct()->ExportText(NewDefaultString, &Strong, &Strong, nullptr, PPF_SerializedAsImportText, nullptr);
	}
	else
	{
		FControlRigAssetSoftReference Soft = InReference;
		FControlRigAssetSoftReference::StaticStruct()->ExportText(NewDefaultString, &Soft, &Soft, nullptr, PPF_SerializedAsImportText, nullptr);
	}

	if (NewDefaultString != GraphPinObj->GetDefaultAsString())
	{
		const FScopedTransaction Transaction(LOCTEXT("ChangeControlRigReferencePinValue", "Change Control Rig Reference Pin Value"));
		GraphPinObj->Modify();
		GraphPinObj->GetSchema()->TrySetDefaultValue(*GraphPinObj, NewDefaultString);
		// The display getters re-parse GraphPinObj live, so no cached UI state needs updating here;
		// that also keeps the widget in sync if TrySetDefaultValue normalises or rejects the value.
	}

	if (ComboButton.IsValid())
	{
		ComboButton->SetIsOpen(false);
	}
}

FText SControlRigAssetReferenceGraphPin::GetSelectedDisplayName() const
{
	const FControlRigAssetSoftReference Reference = GetDisplayReference();
	if (!Reference.IsValid())
	{
		return LOCTEXT("NoControlRigReference", "None");
	}
	return SControlRigAssetReferencePicker::GetDisplayName(Reference);
}

FText SControlRigAssetReferenceGraphPin::GetSelectedTooltip() const
{
	const FControlRigAssetSoftReference Reference = GetDisplayReference();

	// Match the class/object pin tooltip ("<class-path> <object-path>") when the asset is already
	// loaded; Get() on a soft reference never forces a load. Otherwise show the soft object path.
	if (const UObject* Object = Reference.Get())
	{
		return FText::FromString(FString::Printf(TEXT("%s %s"), *Object->GetClass()->GetPathName(), *Object->GetPathName()));
	}

	if (Reference.IsValid())
	{
		return FText::FromString(Reference.ToSoftObjectPath().ToString());
	}

	return FText::GetEmpty();
}

void SControlRigAssetReferenceGraphPin::OnUseSelectedClicked()
{
	const FControlRigAssetSoftReference Reference = SControlRigAssetReferencePicker::GetContentBrowserSelectionAsReference();
	if (Reference.IsValid())
	{
		OnReferencePicked(Reference);
	}
}

void SControlRigAssetReferenceGraphPin::OnBrowseClicked() const
{
	const FControlRigAssetSoftReference Reference = GetDisplayReference();
	if (!Reference.IsValid())
	{
		return;
	}

	// Resolve the reference to an on-disk asset. For a BP-based rig the reference is a generated
	// "_C" class path, so the direct lookup misses and we fall back to the loaded editor asset
	// (the UControlRigBlueprint), matching FControlRigAssetReferenceDetails::OnBrowseToAssetClicked.
	const FSoftObjectPath SoftObjectPath = Reference.ToSoftObjectPath();
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	FAssetData SelectedAsset = AssetRegistry.GetAssetByObjectPath(SoftObjectPath.GetWithoutSubPath());
	if (!SelectedAsset.IsValid())
	{
		SelectedAsset = AssetRegistry.GetAssetByObjectPath(Reference.LoadStrongReference().GetEditorAsset());
	}

	if (SelectedAsset.IsValid())
	{
		IContentBrowserSingleton& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get();
		ContentBrowser.SyncBrowserToAssets({ SelectedAsset });
	}
}

TSharedPtr<SGraphPin> FControlRigAssetReferencePinFactory::CreatePin(UEdGraphPin* InPin) const
{
	if (!InPin)
	{
		return nullptr;
	}

	if (InPin->PinType.PinCategory != UEdGraphSchema_K2::PC_Struct)
	{
		return nullptr;
	}

	const UObject* SubCategoryObject = InPin->PinType.PinSubCategoryObject.Get();
	if (SubCategoryObject == FControlRigAssetSoftReference::StaticStruct() ||
		SubCategoryObject == FControlRigAssetStrongReference::StaticStruct())
	{
		return SNew(SControlRigAssetReferenceGraphPin, InPin);
	}

	return nullptr;
}

#undef LOCTEXT_NAMESPACE
