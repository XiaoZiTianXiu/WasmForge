// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ModularRigHierarchyTreeElementKey.h"
#include "RigHierarchyTreeElement.h"

class SModularRigHierarchyTreeItem;
class SModularRigHierarchyTreeView;
class UModularRig;
class UTexture2D;

namespace UE::ControlRigEditor 
{ 
	class FModularRigHierarchyViewModel;
	class FModularRigHierarchyElementWarning;
}

/** An item in the tree */
class FModularRigHierarchyTreeElement 
	: public TSharedFromThis<FModularRigHierarchyTreeElement>
{
	using FModularRigHierarchyElementWarning = UE::ControlRigEditor::FModularRigHierarchyElementWarning;
	using FModularRigHierarchyViewModel = UE::ControlRigEditor::FModularRigHierarchyViewModel;

	// Allow SModularRigHierarchyTreeItem to bind to OnRenameRequested
	friend class SModularRigHierarchyTreeItem;

public:
	/** Creates a module row, which represents the module and its primary connector. */
	[[nodiscard]] static TSharedRef<FModularRigHierarchyTreeElement> MakeModule(
		const TSharedRef<FModularRigHierarchyViewModel>& InModularRigHierarchyViewModel,
		const FName& InModuleName);

	/** Creates a secondary connector row for the given module/connector path. */
	[[nodiscard]] static TSharedRef<FModularRigHierarchyTreeElement> MakeConnector(
		const TSharedRef<FModularRigHierarchyViewModel>& InModularRigHierarchyViewModel,
		const FRigHierarchyModulePath& InConnectorPath);

	/**
	 * Creates a row for a single entry within an array connector's target list. The entry borrows its
	 * parent connector's module and connector so its identity still resolves to the array connector.
	 */
	[[nodiscard]] static TSharedRef<FModularRigHierarchyTreeElement> MakeArrayEntry(
		const TSharedRef<FModularRigHierarchyViewModel>& InModularRigHierarchyViewModel,
		const TSharedRef<FModularRigHierarchyTreeElement>& InParentConnectorElement,
		const int32 InArrayIndex);

	FModularRigHierarchyTreeElement(
		const TSharedRef<FModularRigHierarchyViewModel>& InModularRigHierarchyViewModel,
		FModularRigHierarchyTreeElementKey InKey,
		const bool bInIsPrimary);

	FModularRigHierarchyTreeElement(
		const TSharedRef<FModularRigHierarchyViewModel>& InModularRigHierarchyViewModel,
		const TSharedRef<FModularRigHierarchyTreeElement>& InParentConnectorElement,
		const int32 InArrayIndex);

	/** Returns true if this element is a primary */
	bool IsPrimary() const { return bIsPrimary; }

	/** Returns the key that identifies this row within the tree. */
	const FModularRigHierarchyTreeElementKey& GetKey() const { return Key; }
	
	/** Returns the name of the connector this element handles */
	const FString& GetConnectorName() const { return ConnectorName; }

	/** Returns the name of the module this element handles */
	const FName& GetModuleName() const { return ModuleName; }

	/** Returns the short name of the module this element handles */
	const FName& GetShortModuleName() const { return ShortName; }

	/** Returns the display-row index this element occupies within its array connector, or INDEX_NONE if this element is not an array-connector entry */
	int32 GetArrayIndex() const { return ArrayIndex; }

	/** Returns true if this element is a single entry within an array connector's target list */
	bool IsArrayElement() const { return ArrayIndex != INDEX_NONE; }

	/** Returns true if this element is an array connector's header row */
	bool IsArrayConnectorHeader() const
	{
		return !Children.IsEmpty() && Children[0].IsValid() && Children[0]->IsArrayElement();
	}

	/** Returns the text color to use for this element */
	const FSlateColor& GetTextColor() const { return TextColor; }

	/** Returns the icon brush for this element */
	const FSlateBrush* GetIconBrush() const { return IconBrush; }

	/** Returns the icon color to use for this element */
	const FSlateColor& GetIconColor() const { return IconColor; }

	/** Returns the child elements of this element */
	const TArray<TSharedPtr<FModularRigHierarchyTreeElement>>& GetChildren() const { return Children; };

	/** Adds a child to this element */
	void AddChild(const TSharedPtr<FModularRigHierarchyTreeElement>& Child);

	/** Removes a child to this element */
	void RemoveChild(const TSharedPtr<FModularRigHierarchyTreeElement>& Child);

	/** Requests to rename the modular rig hierarchy element */
	void RequestRename();

	/** Verifies if the module name is valid for this element */
	bool VerifyModuleName(const FText& InNameText, FText& OutErrorMessage) const;

	/** Sets the module name */
	void SetModuleName(const FText& InNameText);

	/** Returns the current warning, or nullptr if no warning exists */
	const TSharedPtr<FModularRigHierarchyElementWarning>& GetWarning() const { return Warning; }

	/** Returns the view model this element belongs to */
	TSharedPtr<FModularRigHierarchyViewModel> GetViewModel() const;

	/** Creates a widget for this element */
	TSharedRef<ITableRow> MakeTreeRowWidget(const TSharedRef<STableViewBase>& InOwnerTable, TSharedRef<FModularRigHierarchyTreeElement> InRigTreeElement, TSharedPtr<SModularRigHierarchyTreeView> InTreeView, bool bPinned);

private:
	void RefreshDisplaySettings(const UModularRig* InModularRig);

	TPair<const FSlateBrush*, FSlateColor> GetBrushAndColor(const UModularRig* InModularRig);

	/** A delegate to notify when RequestRename was called */
	DECLARE_DELEGATE(FOnRenameRequested);

	/** Delegate raised when RequestRename was called, useful for the related editing widget */
	FOnRenameRequested OnRenameRequested;

	/** View outer model for the modular rig hierarchy */
	TWeakPtr<FModularRigHierarchyViewModel> WeakModularRigHierarchyViewModel;

	/** Element Data to display */
	FModularRigHierarchyTreeElementKey Key;
	bool bIsPrimary;

	/** The display-row index this element occupies within its array connector, or INDEX_NONE if this element is not an array-connector entry */
	int32 ArrayIndex = INDEX_NONE;

	FName ModuleName;
	FString ConnectorName;
	FName ShortName;
	TArray<TSharedPtr<FModularRigHierarchyTreeElement>> Children;

	static TMap<FSoftObjectPath, TSharedPtr<FSlateBrush>> IconPathToBrush;
	static TArray<TStrongObjectPtr<UTexture2D>> Icons;

	/** The brush to use when rendering an icon */
	const FSlateBrush* IconBrush = nullptr;

	/** The color to use when rendering an icon */
	FSlateColor IconColor;

	/** The color to use when rendering the label text */
	FSlateColor TextColor;

	/** A warning for this element, or nullptr if there is no warning */
	TSharedPtr<FModularRigHierarchyElementWarning> Warning;
};
