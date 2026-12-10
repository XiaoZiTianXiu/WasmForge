// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorUndoClient.h"
#include "SMetaHumanCharacterEditorToolView.h"

class SVerticalBox;
class UMetaHumanCharacterEditorCostumeItem;
class UMetaHumanCharacterEditorCostumeTool;

/** View for displaying the Costume Tool in the MetahHumanCharacter editor */
class SMetaHumanCharacterEditorCostumeToolView
	: public SMetaHumanCharacterEditorToolView
	, public FSelfRegisteringEditorUndoClient
{
public:
	SLATE_BEGIN_ARGS(SMetaHumanCharacterEditorCostumeToolView)
		{
		}

	SLATE_END_ARGS()

	/** Destructor */
	virtual ~SMetaHumanCharacterEditorCostumeToolView() override;

	/** Constructs the widget */
	void Construct(const FArguments& InArgs, UMetaHumanCharacterEditorCostumeTool* InTool);

protected:
	//~ Begin SMetaHumanCharacterEditorToolView interface
	virtual UInteractiveToolPropertySet* GetToolProperties() const override;
	virtual void MakeToolView() override;
	//~ End of SMetaHumanCharacterEditorToolView interface

	//~ Begin FSelfRegisteringEditorUndoClient interface
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;
	//~ End FSelfRegisteringEditorUndoClient interface

private:
	/** Creates the section widget for showing the Warning panel. */
	TSharedRef<SWidget> CreateCostumeToolViewWarningSection();

	/** Creates the section widget for showing the Grooms properties. */
	TSharedRef<SWidget> CreateCostumeToolViewGroomsSection();

	/** Creates the section widget for showing the Outfit Clothing properties. */
	TSharedRef<SWidget> CreateCostumeToolViewOutfitClothingSection();

	/** Creates the section widget for showing the Skeletal Mesh properties. */
	TSharedRef<SWidget> CreateCostumeToolViewSkeletalMeshSection();

	/** Makes the costume item boxes content, based on the current wardrobe selection. */
	void MakeCostumeItemsBoxes();

	/** Called when a costume item property has been changed. */
	void OnObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent);

	/** Gets the visibility of the warning panel */
	EVisibility GetWarningVisibility() const;

	/** Gets the visibility of the grooms container box. */
	EVisibility GetGroomsBoxVisibility() const;

	/** Gets the visibility of the outfit clothing container box. */
	EVisibility GetOutfitClothingBoxVisibility() const;

	/** Gets the visibility of the skeletal mesh container box. */
	EVisibility GetSkeletalMeshBoxVisibility() const;

	/** True if the given name is one of the given enum's values. */
	bool IsNameEnumValue(UEnum* EnumPtr, const FName& NameToCheck) const;

	/** Refreshes the panel asset views widgets. */
	void Refresh();

	/** Unique pointer to the property change transaction. */
	TUniquePtr<FScopedTransaction> PropertyChangeTransaction;

	/** Reference to the container box for grooms. */
	TSharedPtr<SVerticalBox> GroomsBox;

	/** Reference to the container box for outfit clothing. */
	TSharedPtr<SVerticalBox> OutfitClothingBox;

	/** Reference to the container box for skeletal meshes. */
	TSharedPtr<SVerticalBox> SkeletalMeshesBox;
};
