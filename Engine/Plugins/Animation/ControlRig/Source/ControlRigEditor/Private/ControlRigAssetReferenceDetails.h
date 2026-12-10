// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ControlRigAssetReference.h"
#include "IControlRigEditorModule.h"
#include "IPropertyTypeCustomization.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Views/ITableRow.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableViewBase.h"

class IPropertyHandle;

class FControlRigAssetReferenceDetails : public IPropertyTypeCustomization
{
	TWeakPtr<IPropertyHandle> WeakStructPropertyHandle;
	bool bPropertyIsStrongReference;
	TArray<TSharedRef<FControlRigAssetSoftReference>> Entries;
	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<SListView<TSharedRef<FControlRigAssetSoftReference>>> AssetList;
	FString FilterText;
	FControlRigAssetSoftReference SelectedSource;
	TSharedPtr<SComboButton> ComboButton;
	TSharedPtr<FControlRigClassFilter> AssetFilter;
	
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShareable(new FControlRigAssetReferenceDetails);
	}

	/** IPropertyTypeCustomization interface */
	virtual void CustomizeHeader(TSharedRef<class IPropertyHandle> InStructPropertyHandle, class FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InStructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<class IPropertyHandle> InStructPropertyHandle, class IDetailChildrenBuilder& InStructBuilder, IPropertyTypeCustomizationUtils& InStructCustomizationUtils) override;

	TSharedRef<SWidget> MakeComboMenuContent();
	void OnBrowseToAssetClicked() const;
	void OnUseSelectedClicked();

	/** Writes InReference into the customized property (loading it for the strong-reference case). */
	void ApplyReference(const FControlRigAssetSoftReference& InReference);
};
