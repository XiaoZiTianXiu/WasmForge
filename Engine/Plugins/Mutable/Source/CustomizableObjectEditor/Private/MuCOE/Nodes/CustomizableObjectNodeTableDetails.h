// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CustomizableObjectNodeDetails.h"
#include "IDetailCustomization.h"

#include "UObject/WeakObjectPtr.h"

namespace ESelectInfo { enum Type : int; }

class FString;
class IDetailLayoutBuilder;
class ISinglePropertyView;
class FReply;
class SButton;
class SSearchableComboBox;
class STextBlock;
class STextComboBox;
class SWidget;
class UCustomizableObjectLayout;
class UCustomizableObjectNodeTable;
struct FSlateColor;
struct FLayoutEditorMeshSection;


/** Copy Material node details panel. Hides all properties from the inheret Material node. */
class FCustomizableObjectNodeTableDetails : public FCustomizableObjectNodeDetails
{
public:
	
	static TSharedRef<IDetailCustomization> MakeInstance();

	// ILayoutDetails interface
	/** Hides details copied from CustomizableObjectNodeMaterial. */
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;

private:

	// Details -------------
	// Generates Mesh columns combobox options
	void GenerateMeshSectionOptions(TArray<FLayoutEditorMeshSection>& OutMeshSections);

	// Function called when the table node has been refreshed
	void OnNodePinValueChanged();


	// Mutable UI Metadata Category -------------

	// Generates MutableMetadata columns combobox options
	// Returns the current selected option or a null pointer
	TSharedPtr<FString> GenerateMutableMetaDataColumnComboBoxOptions();

	// Generates Thumbnail columns combobox options
	// Returns the current selected option or a null pointer
	TSharedPtr<FString> GenerateThumbnailColumnComboBoxOptions();

	// Callbacks to regenerate the combobox options
	void OnOpenMutableMetadataComboBox();
	void OnOpenThumbnailComboBox();

	// OnComboBoxSelectionChanged Callbacks
	void OnMutableMetaDataColumnComboBoxSelectionChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo);
	void OnThumbnailColumnComboBoxSelectionChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo);

	// If the property selected in the combobox does not exist anymore, returns a red color.
	FSlateColor GetComboBoxTextColor(TArray<TSharedPtr<FString>>* CurrentOptions, const FName ColumnName) const;

	// OnComboBoxSelectionChanged Callbacks for ComboBox
	void OnMutableMetaDataColumnComboBoxSelectionReset();
	void OnThumbnailColumnComboBoxSelectionReset();


	// Compilation Restrictions Category -------------

	// Generates MutableMetadata columns combobox options
	// Returns the current selected option or a null pointer
	TSharedPtr<FString> GenerateVersionColumnComboBoxOptions();

	// Callback to regenerate the combobox options
	void OnOpenVersionColumnComboBox();
	
	// OnComboBoxSelectionChanged Callback for Layout ComboBox
	void OnVersionColumnComboBoxSelectionChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo);
	
	// Sets the combo box selection color
	FSlateColor GetVersionColumnComboBoxTextColor(TArray<TSharedPtr<FString>>* CurrentOptions) const;
	
	// OnComboBoxSelectionChanged Callback for Layout ComboBox
	void OnVersionColumnComboBoxSelectionReset();

private:

	// Details -------------
	// Pointer to the node represented in this details
	TWeakObjectPtr<UCustomizableObjectNodeTable> Node;

	// Mutable UI Metadata -------------
	// Array with the name of the MutableMetaData columns
	TArray<TSharedPtr<FString>> MutableMetaDataColumnsOptionNames;
	
	TArray<TSharedPtr<FString>> ThumbnailColumnOptionNames;

	// ComboBox widget to select a MutableMetaDatacolumn from the NodeTable
	TSharedPtr<STextComboBox> MutableMetaDataComboBox;
	
	// ComboBox widget to select a Thumbnail Column from the NodeTable
	TSharedPtr<STextComboBox> ThumbnailComboBox;


	// Version Bridge -------------
	// Array with the name of the Version columns
	TArray<TSharedPtr<FString>> VersionColumnsOptionNames;
	
	// ComboBox widget to select a VersionColumn from the NodeTable
	TSharedPtr<STextComboBox> VersionColumnsComboBox;

};
