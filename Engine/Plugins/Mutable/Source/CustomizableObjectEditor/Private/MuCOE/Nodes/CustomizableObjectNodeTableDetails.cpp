// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeTableDetails.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "IDetailGroup.h"
#include "IDetailsView.h"
#include "MuCOE/CustomizableObjectLayout.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTable.h"
#include "MuCOE/SCustomizableObjectLayoutEditor.h"
#include "MuCOE/UnrealEditorPortabilityHelpers.h"
#include "Widgets/Input/SSearchableComboBox.h"
#include "Styling/SlateColor.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/STextComboBox.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectDetails"


TSharedRef<IDetailCustomization> FCustomizableObjectNodeTableDetails::MakeInstance()
{
	return MakeShareable(new FCustomizableObjectNodeTableDetails);
}


void FCustomizableObjectNodeTableDetails::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder)
{
	IDetailCustomization::CustomizeDetails(DetailBuilder);

	Node = 0;

	TSharedPtr<const IDetailsView> DetailsView = DetailBuilder->GetDetailsViewSharedPtr();

	if (DetailsView && DetailsView->GetSelectedObjects().Num())
	{
		Node = Cast<UCustomizableObjectNodeTable>(DetailsView->GetSelectedObjects()[0].Get());
	}

	if (Node.IsValid())
	{
		IDetailCategoryBuilder& CustomizableObjectCategory = DetailBuilder->EditCategory("TableProperties");
		IDetailCategoryBuilder& CompilationRestrictionsCategory = DetailBuilder->EditCategory("CompilationRestrictions");
		DetailBuilder->HideProperty("VersionColumn");
		DetailBuilder->HideProperty("CompilationFilterColumn");
		IDetailCategoryBuilder& UICategory = DetailBuilder->EditCategory("UI");
		DetailBuilder->HideProperty("ParamUIMetadataColumn");
		DetailBuilder->HideProperty("ThumbnailColumn");

		// Attaching the Posrecontruct delegate to force a refresh of the details
		Node->PostReconstructNodeDelegate.AddSP(this, &FCustomizableObjectNodeTableDetails::OnNodePinValueChanged);

		TSharedPtr<FString> CurrentMutableMetadataColumn = GenerateMutableMetaDataColumnComboBoxOptions();
		TSharedPtr<FString> CurrentVersionColumn = GenerateVersionColumnComboBoxOptions();
		TSharedPtr<FString> CurrentThumbnailColumn = GenerateThumbnailColumnComboBoxOptions();

		CustomizableObjectCategory.AddProperty("ParameterName");
		TSharedRef<IPropertyHandle> AddNoneOptionProperty = DetailBuilder->GetProperty("bAddNoneOption");
		TSharedRef<IPropertyHandle> UseMaterialColorProperty = DetailBuilder->GetProperty("bUseMaterialColor");
		TSharedRef<IPropertyHandle> UseMaterialFloatProperty = DetailBuilder->GetProperty("bUseMaterialFloat");

		IDetailGroup& AddNoneGroup = CustomizableObjectCategory.AddGroup(TEXT("TableNode_NoneOptionGroup"), LOCTEXT("TableNode_NoneOptionGroup", "Add None Option"), false, true);
		AddNoneGroup.HeaderProperty(AddNoneOptionProperty);
		AddNoneGroup.AddPropertyRow(UseMaterialColorProperty);
		AddNoneGroup.AddPropertyRow(UseMaterialFloatProperty);

		CompilationRestrictionsCategory.AddCustomRow(LOCTEXT("VersionColumn_Selector", "VersionColumn"))
			.NameContent()
			[
				SNew(STextBlock)
					.Text(LOCTEXT("VersionColumn_SelectorText", "Version Column"))
					.ToolTipText(LOCTEXT("VersionColumn_SelectorTooltip", "Select the column that contains the version of each row."))
					.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			[
				SAssignNew(VersionColumnsComboBox, STextComboBox)
					.InitiallySelectedItem(CurrentVersionColumn)
					.OptionsSource(&VersionColumnsOptionNames)
					.OnComboBoxOpening(this, &FCustomizableObjectNodeTableDetails::OnOpenVersionColumnComboBox)
					.OnSelectionChanged(this, &FCustomizableObjectNodeTableDetails::OnVersionColumnComboBoxSelectionChanged)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.ColorAndOpacity(this, &FCustomizableObjectNodeTableDetails::GetVersionColumnComboBoxTextColor, &VersionColumnsOptionNames)
			]
			.OverrideResetToDefault(FResetToDefaultOverride::Create(FSimpleDelegate::CreateSP(this, &FCustomizableObjectNodeTableDetails::OnVersionColumnComboBoxSelectionReset)));

		UICategory.AddCustomRow(LOCTEXT("MutableUIMetadataColumn_Selector", "MutableUIMetadataColumn"))
			.NameContent()
			[
				SNew(STextBlock)
					.Text(LOCTEXT("MutableUIMetadataColumn_SelectorText", "Options UI Metadata Column"))
					.ToolTipText(LOCTEXT("MutableUIMetadataColumn_SelectorTooltip", "Select a column that contains a Parameter UI Metadata for each Parameter Option (table row)."))
					.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			[
				SAssignNew(MutableMetaDataComboBox, STextComboBox)
					.InitiallySelectedItem(CurrentMutableMetadataColumn)
					.OptionsSource(&MutableMetaDataColumnsOptionNames)
					.OnComboBoxOpening(this, &FCustomizableObjectNodeTableDetails::OnOpenMutableMetadataComboBox)
					.OnSelectionChanged(this, &FCustomizableObjectNodeTableDetails::OnMutableMetaDataColumnComboBoxSelectionChanged)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.ColorAndOpacity(this, &FCustomizableObjectNodeTableDetails::GetComboBoxTextColor, &MutableMetaDataColumnsOptionNames, Node->ParamUIMetadataColumn)
			]
			.OverrideResetToDefault(FResetToDefaultOverride::Create(FSimpleDelegate::CreateSP(this, &FCustomizableObjectNodeTableDetails::OnMutableMetaDataColumnComboBoxSelectionReset)));

		UICategory.AddCustomRow(LOCTEXT("ThumbnailColumn_Selector", "ThumbnailColumn"))
			.NameContent()
			[
				SNew(STextBlock)
					.Text(LOCTEXT("ThumbnailColumn_SelectorText", "Options Thumbnail Column"))
					.ToolTipText(LOCTEXT("ThumbnailColumn_SelectorTooltip", "Select a column that contains the assets to use its thumbnails as Option thumbnails."))
					.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			[
				SAssignNew(ThumbnailComboBox, STextComboBox)
					.InitiallySelectedItem(CurrentThumbnailColumn)
					.OptionsSource(&ThumbnailColumnOptionNames)
					.OnComboBoxOpening(this, &FCustomizableObjectNodeTableDetails::OnOpenThumbnailComboBox)
					.OnSelectionChanged(this, &FCustomizableObjectNodeTableDetails::OnThumbnailColumnComboBoxSelectionChanged)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.ColorAndOpacity(this, &FCustomizableObjectNodeTableDetails::GetComboBoxTextColor, &MutableMetaDataColumnsOptionNames, Node->ThumbnailColumn)
			]
			.OverrideResetToDefault(FResetToDefaultOverride::Create(FSimpleDelegate::CreateSP(this, &FCustomizableObjectNodeTableDetails::OnThumbnailColumnComboBoxSelectionReset)));

		// Array of MeshSections and their editable layouts
		TArray<FLayoutEditorMeshSection> MeshSectionsAndLayouts;
		GenerateMeshSectionOptions(MeshSectionsAndLayouts);

		TSharedPtr<SCustomizableObjectLayoutEditor> LayoutBlocksEditor = SNew(SCustomizableObjectLayoutEditor)
			.Node(Node.Get())
			.MeshSections(MeshSectionsAndLayouts);

		FCustomizableObjectLayoutEditorDetailsBuilder LayoutEditorBuilder;
		LayoutEditorBuilder.LayoutEditor = LayoutBlocksEditor;
		LayoutEditorBuilder.bShowLayoutSelector = true;
		LayoutEditorBuilder.bShowPackagingStrategy = true;
		LayoutEditorBuilder.bShowAutomaticGenerationSettings = true;
		LayoutEditorBuilder.bShowGridSize = true;
		LayoutEditorBuilder.bShowMaxGridSize = true;
		LayoutEditorBuilder.bShowReductionMethods = true;
		LayoutEditorBuilder.bShowWarningSettings = true;

		LayoutEditorBuilder.CustomizeDetails(*DetailBuilder.Get());

		LayoutBlocksEditor->UpdateLayout(nullptr);
	}
}


void FCustomizableObjectNodeTableDetails::GenerateMeshSectionOptions(TArray<FLayoutEditorMeshSection>& OutMeshSections)
{
	// Add first element to clear selection
	OutMeshSections.Empty();

	const UScriptStruct* TableStruct = Node->GetTableNodeStruct();

	if (!TableStruct)
	{
		return;
	}

	// Get mesh columns only
	for (TFieldIterator<FProperty> It(TableStruct); It; ++It)
	{
		FProperty* ColumnProperty = *It;

		if (!ColumnProperty)
		{
			continue;
		}

		if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(ColumnProperty))
		{
			if (SoftObjectProperty->PropertyClass->IsChildOf(USkeletalMesh::StaticClass())
				|| SoftObjectProperty->PropertyClass->IsChildOf(UStaticMesh::StaticClass()))
			{
				FString MeshColumnName = ColumnProperty->GetAuthoredName();

				for (const UEdGraphPin* Pin : Node->GetAllNonOrphanPins())
				{
					const UCustomizableObjectNodeTableMeshPinData* PinData = Cast<UCustomizableObjectNodeTableMeshPinData >(Node->GetPinData(*Pin));

					if (!PinData || PinData->ColumnPropertyName != MeshColumnName || Node->GetPinMeshType(Pin) != ETableMeshPinType::SKELETAL_MESH)
					{
						continue;
					}

					if (PinData && PinData->ColumnPropertyName == MeshColumnName)
					{
						FLayoutEditorMeshSection& MeshSection = OutMeshSections.AddDefaulted_GetRef();
						MeshSection.MeshName = MakeShareable(new FString(Pin->PinName.ToString()));

						for (UCustomizableObjectLayout* Layout : PinData->Layouts)
						{
							MeshSection.Layouts.Add(Layout);
						}
					}
				}
			}
		}
	}
}


void FCustomizableObjectNodeTableDetails::OnNodePinValueChanged()
{
	RefreshDetails();
}


// Metadata Category --------------------------------------------------------------------------------

TSharedPtr<FString> FCustomizableObjectNodeTableDetails::GenerateMutableMetaDataColumnComboBoxOptions()
{
	const UScriptStruct* TableStruct = Node->GetTableNodeStruct();
	TSharedPtr<FString> CurrentSelection;
	MutableMetaDataColumnsOptionNames.Reset();

	if (!TableStruct)
	{
		return CurrentSelection;
	}

	// Iterating struct Options
	for (TFieldIterator<FProperty> It(TableStruct); It; ++It)
	{
		FProperty* ColumnProperty = *It;

		if (!ColumnProperty)
		{
			continue;
		}

		if (const FStructProperty* StructProperty = CastField<FStructProperty>(ColumnProperty))
		{
			if (StructProperty->Struct == FMutableParamUIMetadata::StaticStruct())
			{
				TSharedPtr<FString> Option = MakeShareable(new FString(ColumnProperty->GetDisplayNameText().ToString()));
				MutableMetaDataColumnsOptionNames.Add(Option);

				if (*Option == Node->ParamUIMetadataColumn)
				{
					CurrentSelection = MutableMetaDataColumnsOptionNames.Last();
				}
			}
		}
	}

	if (!Node->ParamUIMetadataColumn.IsNone() && !CurrentSelection)
	{
		MutableMetaDataColumnsOptionNames.Add(MakeShareable(new FString(Node->ParamUIMetadataColumn.ToString())));
		CurrentSelection = MutableMetaDataColumnsOptionNames.Last();
	}

	return CurrentSelection;
}


void FCustomizableObjectNodeTableDetails::OnOpenMutableMetadataComboBox()
{
	TSharedPtr<FString> CurrentSelection = GenerateMutableMetaDataColumnComboBoxOptions();

	if (MutableMetaDataComboBox.IsValid())
	{
		MutableMetaDataComboBox->ClearSelection();
		MutableMetaDataComboBox->RefreshOptions();
		MutableMetaDataComboBox->SetSelectedItem(CurrentSelection);
	}
}


void FCustomizableObjectNodeTableDetails::OnMutableMetaDataColumnComboBoxSelectionChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo)
{
	if (Selection && Node->ParamUIMetadataColumn != FName(*Selection) 
		&& (SelectInfo == ESelectInfo::OnKeyPress || SelectInfo == ESelectInfo::OnMouseClick))
	{
		Node->ParamUIMetadataColumn = FName(*Selection);
		Node->MarkPackageDirty();
	}
}


FSlateColor FCustomizableObjectNodeTableDetails::GetComboBoxTextColor(TArray<TSharedPtr<FString>>* CurrentOptions, const FName ColumnName) const
{	
	if (Node->FindColumnProperty(ColumnName) || ColumnName.IsNone())
	{
		return FSlateColor::UseForeground();
	}

	// Table Struct null or does not contain the selected property anymore
	return FSlateColor(FLinearColor(0.9f, 0.05f, 0.05f, 1.0f));
}


void FCustomizableObjectNodeTableDetails::OnMutableMetaDataColumnComboBoxSelectionReset()
{
	Node->ParamUIMetadataColumn = NAME_None;

	if (MutableMetaDataComboBox.IsValid())
	{
		GenerateMutableMetaDataColumnComboBoxOptions();
		MutableMetaDataComboBox->ClearSelection();
		MutableMetaDataComboBox->RefreshOptions();
	}
}


TSharedPtr<FString> FCustomizableObjectNodeTableDetails::GenerateThumbnailColumnComboBoxOptions()
{
	const UScriptStruct* TableStruct = Node->GetTableNodeStruct();
	TSharedPtr<FString> CurrentSelection;
	ThumbnailColumnOptionNames.Reset();

	if (!TableStruct)
	{
		return CurrentSelection;
	}

	// Iterating struct Options
	for (TFieldIterator<FProperty> It(TableStruct); It; ++It)
	{
		FProperty* ColumnProperty = *It;

		if (!ColumnProperty)
		{
			continue;
		}

		if (const FSoftObjectProperty* ObjectProperty = CastField<FSoftObjectProperty>(ColumnProperty))
		{
			TSharedPtr<FString> Option = MakeShareable(new FString(ColumnProperty->GetDisplayNameText().ToString()));
			ThumbnailColumnOptionNames.Add(Option);

			if (*Option == Node->ThumbnailColumn)
			{
				CurrentSelection = ThumbnailColumnOptionNames.Last();
			}
		}
	}

	if (!Node->ThumbnailColumn.IsNone() && !CurrentSelection)
	{
		ThumbnailColumnOptionNames.Add(MakeShareable(new FString(Node->ThumbnailColumn.ToString())));
		CurrentSelection = ThumbnailColumnOptionNames.Last();
	}

	return CurrentSelection;
}


void FCustomizableObjectNodeTableDetails::OnOpenThumbnailComboBox()
{
	TSharedPtr<FString> CurrentSelection = GenerateThumbnailColumnComboBoxOptions();

	if (ThumbnailComboBox.IsValid())
	{
		ThumbnailComboBox->ClearSelection();
		ThumbnailComboBox->RefreshOptions();
		ThumbnailComboBox->SetSelectedItem(CurrentSelection);
	}
}


void FCustomizableObjectNodeTableDetails::OnThumbnailColumnComboBoxSelectionChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo)
{
	if (Selection && Node->ThumbnailColumn != FName(*Selection)
		&& (SelectInfo == ESelectInfo::OnKeyPress || SelectInfo == ESelectInfo::OnMouseClick))
	{
		Node->ThumbnailColumn = FName(*Selection);
		Node->MarkPackageDirty();
	}
}


void FCustomizableObjectNodeTableDetails::OnThumbnailColumnComboBoxSelectionReset()
{
	Node->ThumbnailColumn = NAME_None;

	if (ThumbnailComboBox.IsValid())
	{
		GenerateThumbnailColumnComboBoxOptions();
		ThumbnailComboBox->ClearSelection();
		ThumbnailComboBox->RefreshOptions();
	}
}


// Compilation Restrictions Category --------------------------------------------------------------------------------

TSharedPtr<FString> FCustomizableObjectNodeTableDetails::GenerateVersionColumnComboBoxOptions()
{
	const UScriptStruct* TableStruct = Node->GetTableNodeStruct();
	TSharedPtr<FString> CurrentSelection;
	VersionColumnsOptionNames.Reset();

	if (!TableStruct)
	{
		return CurrentSelection;
	}

	// Iterating struct Options
	for (TFieldIterator<FProperty> It(TableStruct); It; ++It)
	{
		FProperty* ColumnProperty = *It;

		if (!ColumnProperty)
		{
			continue;
		}

		TSharedPtr<FString> Option = MakeShareable(new FString(ColumnProperty->GetDisplayNameText().ToString()));
		VersionColumnsOptionNames.Add(Option);

		if (*Option == Node->VersionColumn)
		{
			CurrentSelection = VersionColumnsOptionNames.Last();
		}
	}

	if (!Node->VersionColumn.IsNone() && !CurrentSelection)
	{
		VersionColumnsOptionNames.Add(MakeShareable(new FString(Node->VersionColumn.ToString())));
		CurrentSelection = VersionColumnsOptionNames.Last();
	}

	return CurrentSelection;
}


void FCustomizableObjectNodeTableDetails::OnOpenVersionColumnComboBox()
{
	TSharedPtr<FString> CurrentSelection = GenerateVersionColumnComboBoxOptions();

	if (VersionColumnsComboBox.IsValid())
	{
		VersionColumnsComboBox->ClearSelection();
		VersionColumnsComboBox->RefreshOptions();
		VersionColumnsComboBox->SetSelectedItem(CurrentSelection);
	}
}


void FCustomizableObjectNodeTableDetails::OnVersionColumnComboBoxSelectionChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo)
{
	if (Selection && Node->VersionColumn != FName(*Selection)
		&& (SelectInfo == ESelectInfo::OnKeyPress || SelectInfo == ESelectInfo::OnMouseClick))
	{
		Node->VersionColumn = FName(*Selection);
		Node->MarkPackageDirty();
	}
}


FSlateColor FCustomizableObjectNodeTableDetails::GetVersionColumnComboBoxTextColor(TArray<TSharedPtr<FString>>* CurrentOptions) const
{
	if (Node->FindColumnProperty(Node->VersionColumn) || Node->VersionColumn.IsNone())
	{
		return FSlateColor::UseForeground();
	}

	// Table Struct null or does not contain the selected property anymore
	return FSlateColor(FLinearColor(0.9f, 0.05f, 0.05f, 1.0f));
}


void FCustomizableObjectNodeTableDetails::OnVersionColumnComboBoxSelectionReset()
{
	Node->VersionColumn = NAME_None;

	if (VersionColumnsComboBox.IsValid())
	{
		GenerateVersionColumnComboBoxOptions();
		VersionColumnsComboBox->ClearSelection();
		VersionColumnsComboBox->RefreshOptions();
	}
}

#undef LOCTEXT_NAMESPACE
