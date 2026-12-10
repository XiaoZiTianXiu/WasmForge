// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/BlendMask/SAbstractBlendMaskView.h"

#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSpinBox.h"
#include "UAFStyle.h"

#define LOCTEXT_NAMESPACE "SAbstractBlendMaskView"

namespace UE::UAF::Editor
{
	namespace BlendMaskViewColumns
	{
		static const FName ColumnId_Identifier("Identifier");
		static const FName ColumnId_Override("Override");
		static const FName ColumnId_Value("Value");
	}

	void SAbstractBlendMaskViewRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable)
	{
		Item = InArgs._Item;

		SMultiColumnTableRow<FBlendMaskRowPtr>::Construct
		(
			FSuperRowType::FArguments(),
			InOwnerTable
		);
	}

	TSharedRef<SWidget> SAbstractBlendMaskViewRow::GenerateWidgetForColumn(const FName& InColumnName)
	{
		using namespace BlendMaskViewColumns;

		if (InColumnName == ColumnId_Identifier)
		{
			return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SExpanderArrow, SharedThis(this))
				.ShouldDrawWires(true)
			]
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.AutoWidth()
			.Padding(2.0f)
			[
				SNew(SImage)
				.Image(FUAFStyle::Get().GetBrush("AbstractSkeleton.Set"))
			]
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.Padding(2.0f)
			[
				SNew(STextBlock)
				.Text(Item->Identifier)
			];
		}
		else if (InColumnName == ColumnId_Override)
		{
			return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.IsEnabled(!Item->IsRootSet)
			.OnClicked_Lambda([this]()
			{
				Item->OnSetOverridden.ExecuteIfBound(!Item->bIsOverridden);
				return FReply::Handled();
			})
			.ContentPadding(2.0f)
			[
				SNew(SImage)
				.Image_Lambda([this]()
				{
					if (Item->bIsOverridden)
					{
						if (Item->bHasOverriddenChildren)
						{
							return FAppStyle::GetBrush(TEXT("DetailsView.OverrideHereInside"));
						}
						else
						{
							return FAppStyle::GetBrush(TEXT("DetailsView.OverrideHere"));
						}
					}
					else
					{
						if (Item->bHasOverriddenChildren)
						{
							return FAppStyle::GetBrush(TEXT("DetailsView.OverrideInside"));
						}
						else
						{
							return FAppStyle::GetBrush(TEXT("DetailsView.OverrideNone"));
						}
					}
				})
				.ColorAndOpacity(FSlateColor::UseForeground())
			];
		}
		else if (InColumnName == ColumnId_Value)
		{
			return SNew(SSpinBox<float>)
			.IsEnabled_Lambda([this]()
			{
				return Item->bIsOverridden;
			})
			.Value_Lambda([this]()
			{
				return Item->Value;
			})
			.MinValue(0.0f)
			.MaxValue(1.0f)
			.OnValueChanged_Lambda([this](float InNewValue)
			{
				Item->Value = InNewValue;
				Item->OnSetValue.ExecuteIfBound(InNewValue);
			});
		}
		else
		{
			return SNullWidget::NullWidget;
		}
	}

	void SAbstractBlendMaskView::Construct(const FArguments& InArgs)
	{
		using namespace BlendMaskViewColumns;

		WeakBlendMask = InArgs._BlendMask;
		if (TObjectPtr<UUAFAbstractBlendMask> BlendMask = WeakBlendMask.Get())
		{
			(void)BlendMask->RegisterOnSetsChanged(FSimpleDelegate::CreateSP(this, &SAbstractBlendMaskView::RequestRefreshSets));
			(void)BlendMask->RegisterOnWeightsChanged(FSimpleDelegate::CreateSP(this, &SAbstractBlendMaskView::RequestRefreshWeights));
		}

		ChildSlot
		[
			SAssignNew(TreeView, STreeView<FBlendMaskRowPtr>)
			.TreeItemsSource(&RootItems)
			.OnGenerateRow(this, &SAbstractBlendMaskView::OnGenerateRow)
			.OnGetChildren(this, &SAbstractBlendMaskView::OnGetChildren)
			.SelectionMode(ESelectionMode::Single)
			.HeaderRow
			(
				SNew(SHeaderRow)
				+ SHeaderRow::Column(ColumnId_Identifier)
				.DefaultLabel(LOCTEXT("Identifier", "Set"))
				.FillWidth(0.3f)
				+ SHeaderRow::Column(ColumnId_Override)
				.FixedWidth(24.0f)
				.HAlignHeader(HAlign_Center)
				.VAlignHeader(VAlign_Center)
				.HAlignCell(HAlign_Fill)
				.VAlignCell(VAlign_Fill)
				[
					SNew(SBox)
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Center)
					[
						SNew(SImage)
						.ColorAndOpacity(FSlateColor::UseForeground())
						.Image(FAppStyle::GetBrush("DetailsView.OverrideHere"))
					]
				]
				+ SHeaderRow::Column(ColumnId_Value)
				.DefaultLabel(LOCTEXT("Value", "Value"))
				.FillWidth(0.7f)
			)
		];

		RefreshSets();

		for (FBlendMaskRowPtr& TreeItem : GetAllItems())
		{
			TreeView->SetItemExpansion(TreeItem, true);
		}
	}
	
	void SAbstractBlendMaskView::Tick(const FGeometry& InAllottedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		if (bRequestRefreshSets)
		{
			RefreshSets();
			bRequestRefreshSets = false;
		}
		
		if (bRequestRefreshWeights)
		{
			RefreshWeights();
			bRequestRefreshWeights = false;	
		}
	}

	TSharedRef<ITableRow> SAbstractBlendMaskView::OnGenerateRow(FBlendMaskRowPtr InItem, const TSharedRef<STableViewBase>& InOwnerTable)
	{
		return SNew(SAbstractBlendMaskViewRow, InOwnerTable)
		.Item(InItem);
	}
	
	void SAbstractBlendMaskView::OnGetChildren(FBlendMaskRowPtr InItem, TArray<FBlendMaskRowPtr>& OutChildren) const
	{
		OutChildren.Append(InItem->Children);
	}

	void SAbstractBlendMaskView::RequestRefreshSets()
	{
		bRequestRefreshSets = true;
	}

	void SAbstractBlendMaskView::RefreshSets()
	{
		RootItems.Empty();

		if (TObjectPtr<UUAFAbstractBlendMask> BlendMask = WeakBlendMask.Get())
		{
			if (UAbstractSkeletonSetCollection* SetCollection = BlendMask->GetSetCollection())
			{
				TConstArrayView<FUAFNamedSetWeight> NewSetWeights = BlendMask->GetSetWeights();
			
				const auto HasOverriddenChildren = [&NewSetWeights](FUAFSetGuid InSetGuid)
				{
					return NewSetWeights.ContainsByPredicate([InSetGuid](const FUAFNamedSetWeight& SetWeight)
					{
						return SetWeight.ParentSetGuid == InSetGuid && SetWeight.bIsOverridden;
					});
				};

				TMap<FUAFSetGuid, FBlendMaskRowPtr> SetGuidToTreeItem;

		
				for (const FUAFNamedSetWeight& SetWeight : NewSetWeights)
				{
					FBlendMaskRowPtr NewItem = MakeShared<FBlendMaskViewRow>();
					NewItem->SetGuid = SetWeight.SetGuid;
					NewItem->Identifier = FText::FromName(SetCollection->FindSetName(SetWeight.SetGuid));
					NewItem->Value = SetWeight.Weight;
					NewItem->OnSetValue = TDelegate<void(float)>::CreateLambda([WeakBlendMask = this->WeakBlendMask, SetGuid = SetWeight.SetGuid](float InNewValue)
					{
						WeakBlendMask.Get()->SetSetWeight(SetGuid, InNewValue);
					});
					NewItem->bIsOverridden = SetWeight.bIsOverridden;
					NewItem->OnSetOverridden = TDelegate<void(bool)>::CreateLambda([WeakBlendMask = this->WeakBlendMask, SetGuid = SetWeight.SetGuid](bool InIsOverridden)
					{
						WeakBlendMask.Get()->SetSetIsOverridden(SetGuid, InIsOverridden);
					});
					NewItem->bHasOverriddenChildren = HasOverriddenChildren(SetWeight.SetGuid);
					NewItem->IsRootSet = !SetWeight.ParentSetGuid.IsValid();
				
					if (SetWeight.ParentSetGuid.IsValid())
					{
						FBlendMaskRowPtr ParentTreeItem = SetGuidToTreeItem.FindChecked(SetWeight.ParentSetGuid);
						ParentTreeItem->Children.Add(NewItem);
					}
					else
					{
						RootItems.Add(NewItem);
					}
					SetGuidToTreeItem.Add(SetWeight.SetGuid, NewItem);
				}
			}
		}
		
		TreeView->RequestTreeRefresh();
	}
	
	void SAbstractBlendMaskView::RequestRefreshWeights()
	{
		bRequestRefreshWeights = true;
	}

	void SAbstractBlendMaskView::RefreshWeights()
	{
		if (const UUAFAbstractBlendMask* BlendMask = static_cast<const UUAFAbstractBlendMask*>(WeakBlendMask.Get()))
		{
			for (const FBlendMaskRowPtr& Item : GetAllItems())
			{
				const FUAFNamedSetWeight* SetWeight = BlendMask->FindSetWeight(Item->SetGuid);
				check(SetWeight);
			
				Item->Value = SetWeight->Weight;
				Item->bIsOverridden = SetWeight->bIsOverridden;
			}
		}
	}
	
	TArray<FBlendMaskRowPtr> SAbstractBlendMaskView::GetAllItems() const
	{
		TArray<FBlendMaskRowPtr> AllItems;
		AllItems.Append(RootItems);
	
		for (int32 Index = 0; Index < AllItems.Num(); ++Index)
		{
			AllItems.Append(AllItems[Index]->Children);
		}
	
		return AllItems;
	}
}

#undef LOCTEXT_NAMESPACE