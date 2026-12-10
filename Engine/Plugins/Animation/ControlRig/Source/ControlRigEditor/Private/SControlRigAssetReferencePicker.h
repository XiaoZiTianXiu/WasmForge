// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ControlRigAssetReference.h"
#include "IControlRigEditorModule.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

#define UE_API CONTROLRIGEDITOR_API



class SControlRigAssetReferencePicker : public SCompoundWidget
{
	DECLARE_DELEGATE_OneParam(FOnSelectionChanged, FControlRigAssetSoftReference);
	SLATE_BEGIN_ARGS(SControlRigAssetReferencePicker)
	{
	}
	SLATE_ARGUMENT(TSharedPtr<FControlRigClassFilter>, Filter)
	SLATE_ARGUMENT(TArray<FControlRigAssetSoftReference>, ExtraAssets)
	SLATE_ARGUMENT(TFunction<bool(const TSharedRef<FControlRigAssetSoftReference> A, const  TSharedRef<FControlRigAssetSoftReference> B)>, SortPredicate)
	SLATE_EVENT(FOnSelectionChanged, OnSelectionChanged)
	SLATE_END_ARGS()
	
	void Construct(const FArguments& InArgs);
	
	TSharedRef<ITableRow> GenerateRow(TSharedRef<FControlRigAssetSoftReference> Entry, const TSharedRef<STableViewBase>& OwnerTable);
	static FText GetDisplayName(const FControlRigAssetSoftReference& Source);

	/**
	 * Returns the Content Browser's current top selection as a Control Rig reference, or an invalid
	 * reference if nothing suitable is selected. Single source of truth for the "Use Selected"
	 * buttons on both the graph pin and the details customization.
	 */
	static FControlRigAssetSoftReference GetContentBrowserSelectionAsReference();
	void OnFilterTextChanged(const FText& InFilterText);
	void RefreshFilteredEntries();

	/** Re-applies the current filter and refreshes the list rows. Call after mutating the filter
	 *  (e.g. toggling "Filter Asset By Skeleton") so the displayed assets update in place. */
	void RefreshAssetList();
	
	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<SListView<TSharedRef<FControlRigAssetSoftReference>>> AssetList;
	TArray<TSharedRef<FControlRigAssetSoftReference>> Entries;
	FControlRigAssetSoftReference SelectedSource;
	FString FilterText;
	
	FOnSelectionChanged OnSelectionChanged;
	TSharedPtr<FControlRigClassFilter> ControlRigFilter;
	TArray<FControlRigAssetSoftReference> ExtraAssets;
	TFunction<bool(const TSharedRef<FControlRigAssetSoftReference> A, const  TSharedRef<FControlRigAssetSoftReference> B)> SortPredicate;
};

#undef UE_API