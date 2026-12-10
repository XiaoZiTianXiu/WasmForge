// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/BlendMask/UAFAbstractBlendMask.h"

namespace UE::UAF::Editor
{
	struct FBlendMaskViewRow
	{
		FUAFSetGuid SetGuid;
		FText Identifier;
		float Value = 0.0f;
		TDelegate<void(float)> OnSetValue;
		bool bIsOverridden = false;
		TDelegate<void(bool)> OnSetOverridden;
		bool bHasOverriddenChildren = false;
		bool IsRootSet = false;

		TArray<TSharedPtr<FBlendMaskViewRow>> Children;
	};

	using FBlendMaskRowPtr = TSharedPtr<FBlendMaskViewRow>;

	class SAbstractBlendMaskViewRow : public SMultiColumnTableRow<FBlendMaskRowPtr>
	{
	public:
		SLATE_BEGIN_ARGS(SAbstractBlendMaskViewRow) {}
			SLATE_ARGUMENT(FBlendMaskRowPtr, Item)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable);

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnName) override;

	private:
		FBlendMaskRowPtr Item;
	};

	class SAbstractBlendMaskView : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAbstractBlendMaskView) {}
			SLATE_ARGUMENT(TWeakObjectPtr<UUAFAbstractBlendMask>, BlendMask)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);

	private:
		virtual void Tick(const FGeometry& InAllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	
		TSharedRef<ITableRow> OnGenerateRow(FBlendMaskRowPtr InItem, const TSharedRef<STableViewBase>& InOwnerTable);
		void OnGetChildren(FBlendMaskRowPtr InItem, TArray<FBlendMaskRowPtr>& OutChildren) const;
		
		void RequestRefreshSets();
		void RefreshSets();
		
		void RequestRefreshWeights();
		void RefreshWeights();
		
		TArray<FBlendMaskRowPtr> GetAllItems() const;

		bool bRequestRefreshSets = false;
		bool bRequestRefreshWeights = false;
		
		TWeakObjectPtr<UUAFAbstractBlendMask> WeakBlendMask;
		TArray<FBlendMaskRowPtr> RootItems;
		TSharedPtr<STreeView<FBlendMaskRowPtr>> TreeView;
	};
}