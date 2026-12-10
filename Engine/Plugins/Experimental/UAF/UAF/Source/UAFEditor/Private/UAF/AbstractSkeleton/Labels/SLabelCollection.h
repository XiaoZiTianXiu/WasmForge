// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "Widgets/SCompoundWidget.h"

class FUICommandList;
class ITableRow;
class UAbstractSkeletonLabelCollection;
template<typename> class SListView;
class SSearchBox;
class STableViewBase;

namespace UE::UAF::Editor
{
	class SLabelCollection : public SCompoundWidget
	{
		SLATE_BEGIN_ARGS(SLabelCollection) {}
		SLATE_END_ARGS()

		virtual ~SLabelCollection();

		virtual void Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonLabelCollection> InLabelCollection);

	private:
		struct FListItem
		{
			FUAFLabelReference Label;

			DECLARE_DELEGATE(FOnRequestRename);
			FOnRequestRename OnRequestRename;

			DECLARE_DELEGATE_RetVal_TwoParams(bool, FCanRenameTo, const FUAFLabelReference, const FName /* New Name */);
			FCanRenameTo CanRenameTo;

			DECLARE_DELEGATE_TwoParams(FOnRenamed, const FUAFLabelReference, const FName /* New Name */);
			FOnRenamed OnRenamed;

			TDelegate<void(const FUAFLabelReference, const UScriptStruct*)> OnTypeChanged;
		};

		friend class SLabelCollectionRow;
		
		using FListItemPtr = TSharedPtr<FListItem>;

		// SCompoundWidget
		virtual void Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime) override;
		virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

		TSharedRef<ITableRow> ListView_OnGenerateRow(FListItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable);

		TSharedPtr<SWidget> ListView_OnContextMenuOpening();

		void ListView_OnItemScrolledIntoView(FListItemPtr InItem, const TSharedPtr<ITableRow>& InWidget);

		void ListView_OnMouseButtonDoubleClick(FListItemPtr InItem);

		void HandleAddLabel();

		void HandleRenameLabel();

		void HandleRemoveLabel();

		void RepopulateListDataIfNeeded();
		
		void RequestRepopulateListData();

		void BindCommands();

		void HandleItemRenamed(const FUAFLabelReference InLabel, const FName NewLabel);

		bool CanRenameItem(const FUAFLabelReference InLabel, const FName NewLabel) const;

		void HandleChangeLabelType(const FUAFLabelReference InLabel, const UScriptStruct* NewType);

		void ApplySearchFilter();

		void HandleLabelsChanged();
		
	private:
		TWeakObjectPtr<UAbstractSkeletonLabelCollection> LabelCollection;

		TSharedPtr<SListView<FListItemPtr>> ListView;

		TArray<FListItemPtr> ListItems;
		
		TArray<FListItemPtr> FilteredItems;

		TSharedPtr<SSearchBox> SearchBox;

		TSharedPtr<FUICommandList> CommandList;

		FListItemPtr ItemToRename;

		FText SearchText;

		FDelegateHandle OnLabelsChangedDelegateHandle;

		bool bListDirty = false;
	};
}