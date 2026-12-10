// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/Hierarchy/Models/ModularRigHierarchyTreeElement.h"
#include "Framework/SlateDelegates.h"
#include "Internationalization/Text.h"
#include "Rigs/RigHierarchyDefines.h"
#include "UObject/ScriptInterface.h"
#include "Widgets/Views/STableRow.h"

class IRigVMEditorAssetInterface;
class SRigHierarchySearchableTreeView;
class UModularRig;
struct FRigHierarchyTreeDelegates;
struct FRigVMTag;

class SModularRigHierarchyTreeItem : 
	public SMultiColumnTableRow<TSharedPtr<FModularRigHierarchyTreeElement>>
{
	using Super = SMultiColumnTableRow<TSharedPtr<FModularRigHierarchyTreeElement>>;

	friend class SModularRigHierarchyTreeView;

public:

	void Construct(
		const FArguments& InArgs, 
		const TSharedRef<STableViewBase>& OwnerTable, 
		const TSharedRef<FModularRigHierarchyTreeElement>& InRigTreeElement, 
		const TSharedPtr<SModularRigHierarchyTreeView>& InTreeView, 
		bool bPinned);

	void OnNameCommitted(const FText& InText, ETextCommit::Type InCommitType) const;
	bool OnVerifyNameChanged(const FText& InText, FText& OutErrorMessage);

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override;

protected:
	//~ Begin SWidget interface
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	//~ End SWidget interface

private:
	/** Creates the widget for the module column */
	TSharedRef<SWidget> CreateModuleNameWidget();

	/** Creates the widget for the warnings column */
	TSharedRef<SWidget> CreateWarningsWidget();

	/** Creates the widget for the nativized column */
	TSharedRef<SWidget> CreateNativizedWidget();

	/** Tints the nativized column's bolt: bright when nativized, muted for the bytecode VM, invisible with no rig to report on */
	FSlateColor GetNativizedIconColor() const;

	/** Returns the tooltip naming which of the two this row's module executes, or empty if it has no rig */
	FText GetNativizedTooltip() const;

	/** Whether this row's module executes nativized C++ rather than interpreting bytecode */
	bool IsModuleNativized() const;

	/** Creates the widget for the connector column, dispatching on whether this row is a single connector, an array connector header, or an array entry */
	TSharedRef<SWidget> CreateConnectorWidget();

	/** Creates the connector-column widget for a single (non-array) connector target picker */
	TSharedRef<SWidget> CreateSingleConnectorWidget();

	/** Creates the connector-column widget hosting an array connector's array-level controls */
	TSharedRef<SWidget> CreateArrayConnectorHeaderWidget();

	/** Creates the connector-column widget editing a single entry of an array connector */
	TSharedRef<SWidget> CreateArrayElementConnectorWidget(const int32 InDisplayIndex);

	/** Creates the label for an array-connector entry row */
	TSharedRef<SWidget> CreateArrayElementLabelWidget();

	/** Called when the reorder handle receives mouse button down, useful to detect drag */
	FReply OnReorderHandleMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);

	/** Creates the Reset / Use-Selected / Select-in-hierarchy button group shared by the single and array-header connector widgets */
	TSharedRef<SWidget> CreateConnectorActionButtons();

	/** Builds one connector action button whose icon fades from subdued to bright on hover */
	TSharedRef<SWidget> CreateConnectorActionButton(
		TSharedPtr<SButton>& OutButton,
		const FSlateBrush* InIcon,
		const FText& InToolTip,
		FOnClicked InOnClicked);

	/** Builds the tree delegates (hierarchy access) used by the connector target pickers in this row */
	FRigHierarchyTreeDelegates MakeConnectorTreeDelegates();

	/** Whether this row's connector is an array connector */
	bool IsArrayConnector() const;

	/** Returns this connector's target at InArrayIndex, or an empty key if the index is out of range */
	FRigElementKey GetArrayElementTargetKey(int32 InArrayIndex) const;

	/** Creates the widget for the module class column */
	TSharedRef<SWidget> CreateModuleClassWidget();

	/** Creates the widget for the module tags column */
	TSharedRef<SWidget> CreateModuleTagsWidget();

	TArray<FRigElementKey> GetTargetKeys() const;

	/** Returns this row element's warning, or nullptr if the element is gone or has no warning */
	TSharedPtr<UE::ControlRigEditor::FModularRigHierarchyElementWarning> GetWarning() const;

	/** Returns the name of the module displayed in this row */
	FText GetModuleName(bool bUseShortName) const;

	/** Returns the tooltip displayed when the module name is hovered */
	FText GetModuleNameTooltip() const;

	/** Returns the name of the module asset displayed in this row */
	FText GetModuleAssetName() const;

	/** Returns the rig vm asset of the module displayed in this row, or nullptr if no module blueprint can be found */
	const TScriptInterface<const IRigVMEditorAssetInterface> GetModuleRigVMAsset() const;

	/** Returns the control rig instance running this row's module, or nullptr if the module has not been instanced */
	UControlRig* GetModuleRig() const;

	/** Returns the view model for the hierarchy view, or nullptr if this row's element is gone */
	TSharedPtr<UE::ControlRigEditor::FModularRigHierarchyViewModel> GetViewModel() const;

	/** Returns the modular rig this row's element belongs to, or nullptr if the view model or rig is gone */
	const UModularRig* GetModularRig() const;

	/** The tree element being displayed in this widget */
	TWeakPtr<FModularRigHierarchyTreeElement> WeakRigTreeElement;
	
	/** The tree view that displays this widget */
	TWeakPtr<SModularRigHierarchyTreeView> WeakTreeView;

	TSharedPtr<SRigHierarchySearchableTreeView> ConnectorComboBox;
	TSharedPtr<SButton> ResetConnectorButton;
	TSharedPtr<SButton> UseSelectedButton;
	TSharedPtr<SButton> SelectElementButton;
	FRigElementKey ConnectorKey;
	TOptional<FModularRigResolveResult> ConnectorMatches;
};
