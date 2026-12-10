// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/Hierarchy/Models/RigHierarchyTreeElement.h"
#include "Editor/Hierarchy/RigHierarchyTreeDelegates.h"
#include "Internationalization/Text.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Widgets/Views/STableRow.h"

class SRigHierarchyTreeView;
enum class EElementNameDisplayMode : uint8;

class SRigHierarchyItem : public STableRow<TSharedPtr<FRigHierarchyTreeElement>>
{
public:

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable, TSharedRef<FRigHierarchyTreeElement> InRigTreeElement, TSharedPtr<SRigHierarchyTreeView> InTreeView, const FRigHierarchyTreeDisplaySettings& InSettings, bool bPinned);

	/** Returns ESelectionMode::None while the tree view holds this row's element to be unselectable. */
	virtual ESelectionMode::Type GetSelectionMode() const override;

	void OnNameCommitted(const FText& InText, ETextCommit::Type InCommitType) const;
	bool OnVerifyNameChanged(const FText& InText, FText& OutErrorMessage);
	static TPair<const FSlateBrush*, FSlateColor> GetBrushForElementType(const URigHierarchy* InHierarchy, const FRigHierarchyKey& InKey);
	static FLinearColor GetColorForControlType(ERigControlType InControlType, UEnum* InControlEnum);

private:
	TWeakPtr<FRigHierarchyTreeElement> WeakRigTreeElement;
	TWeakPtr<SRigHierarchyTreeView> WeakTreeView;
	FRigHierarchyTreeDelegates Delegates;

	FText GetNameForUI() const;
	FText GetName(EElementNameDisplayMode InNameDisplayMode) const;
	FText GetItemTooltip() const;

	friend class SRigHierarchyTreeView;
};
