// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Layout/SScrollBar.h"

template <typename ItemType>
class SExpandableListView : public SListView<ItemType>
{
public:
	void Construct(const typename SListView<ItemType>::FArguments& InArgs)
	{
		SListView<ItemType>::Construct(InArgs);

		this->ScrollBar->SetOnUserScrolled(FOnUserScrolled::CreateSP(this, &SExpandableListView::ScrollBar_OnUserScrolled));
	}

	void ScrollBar_OnUserScrolled(float InScrollOffsetFraction)
	{
		const double ClampedScrollOffsetFraction = FMath::Clamp<double>(InScrollOffsetFraction, 0.0, 1.0);

		double LengthDefault = GetDefaultLengthOfWidget();
		double LengthTotal = GetAbsoluteLengthOfWidgetsTotal();
		double LengthScrolled = ClampedScrollOffsetFraction * LengthTotal;

		double ClampedScrollOffsetInItems = 0.f;

		const TArrayView<const ItemType> Items = this->GetItems();
		if (Items.Num() > 0)
		{
			double LengthSummed = 0.f;
			for (auto& Item : Items)
			{
				double LengthItem = GetAbsoluteLengthOfWidgetFromItem(Item);
				if (LengthSummed + LengthItem >= LengthScrolled)
				{
					ClampedScrollOffsetInItems += (LengthScrolled - LengthSummed) / LengthItem;
					break;
				}
				else
				{
					ClampedScrollOffsetInItems += 1.f;
					LengthSummed += LengthItem;
				}
			}
		}

		this->ScrollTo((float) ClampedScrollOffsetInItems);
	}

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(SExpandableListView::SendFullUpdate);

		SListView<ItemType>::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

		// TODO: Ideally this should be more event based, but the animation to expand/contract the items happens over
		//       several frames so need to poll the height repeatedly.
		UpdateBookkeeping();
		UpdateScrollBar(AllottedGeometry);
	}

	virtual bool Private_IsItemExpanded(const ItemType& InItem) const override
	{
		if (const bool* Expanded = ItemToExpandedMap.Find(InItem))
		{
			return *Expanded;
		}
		return false;
	}

	virtual TSharedRef<ITableRow> GenerateNewWidget(ItemType InItem) override
	{
		TSharedRef<ITableRow> NewListItemWidget = SListView<ItemType>::GenerateNewWidget(InItem);

		// If the item was expanded before, make sure it's expanded again.
		if (Private_IsItemExpanded(InItem))
		{
			NewListItemWidget->ToggleExpansion();
		}
		
		return NewListItemWidget;
	}

	/** True when the rows don't all fit in the viewport, i.e. the list is scrollable.
	Reads the scrollbar state kept up to date each Tick by UpdateScrollBar(). */
	bool IsScrollable() const
	{
		return this->ScrollBar.IsValid() && this->ScrollBar->IsNeeded();
	}

protected:
	// Sets the bookkeeping.
	bool UpdateBookkeeping()
	{
		bool bUpdated = false;

		// Populate bookkeeping with state information on the generated widgets.
		// This is only a subset of all the widgets!
		for (auto& Item : this->WidgetGenerator.ItemsWithGeneratedWidgets)
		{
			const TSharedPtr<ITableRow> WidgetForItem = this->WidgetGenerator.GetWidgetForItem(Item);
			const TSharedRef<SWidget> Widget = WidgetForItem->AsWidget();

			float ItemLength = GetWidgetLengthOfFromItem(Item);
			if (ItemLength > 0.f)
			{
				if (bool* Expanded = ItemToExpandedMap.Find(Item))
				{
					bool bIsExpanded = WidgetForItem->IsItemExpanded();
					bool bWasExpanded = *Expanded;
					if (bIsExpanded != bWasExpanded)
					{
						ItemToExpandedMap.Emplace(Item, bIsExpanded);
						ItemToLengthMap.Emplace(Item, ItemLength);
						bUpdated = true;
					}
					else
					{
						float CurrLength = ItemToLengthMap[Item];
						if (bIsExpanded)
						{
							// Item expands gradually.
							if (ItemLength > CurrLength || CurrLength == 0)
							{
								ItemToExpandedMap.Emplace(Item, bIsExpanded);
								ItemToLengthMap.Emplace(Item, ItemLength);
								bUpdated = true;
							}
						}
						else
						{
							// Item contracts gradually.
							if (ItemLength < CurrLength || CurrLength == 0)
							{
								ItemToExpandedMap.Emplace(Item, bIsExpanded);
								ItemToLengthMap.Emplace(Item, ItemLength);
								bUpdated = true;
							}
						}
					}
				}
				else
				{
					ItemToExpandedMap.Emplace(Item, WidgetForItem->IsItemExpanded());
					ItemToLengthMap.Emplace(Item, ItemLength);
					bUpdated = true;
				}
			}
		}

		if (bUpdated)
		{
			UpdateLength();
		}

		if (bUpdated)
		{
			this->RequestLayoutRefresh();
		}

		return bUpdated;
	}

	// Sets the scrollbar fraction.
	void UpdateScrollBar(const FGeometry& InGeometry)
	{
		const TArrayView<const ItemType> Items = this->GetItems();
		if (Items.Num() > 0)
		{
			int32 Index = 0;

			double LengthTotal = GetAbsoluteLengthOfWidgetsTotal();
			double LengthScrolled = 0;

			double Offset = this->CurrentScrollOffset;
			while (Offset > 0.f)
			{
				double LengthItem = 0.f;
				if (const float* Length = ItemToLengthMap.Find(Items[Index]))
				{
					LengthItem = *Length;
				}
				else
				{
					LengthItem = GetDefaultLengthOfWidget();
				}

				if (Offset >= 1.f)
				{
					LengthScrolled += LengthItem;
				}
				else
				{
					LengthScrolled += LengthItem * Offset;
				}

				Index += 1;
				Offset -= 1.f;
			}

			// The thumb should be the length of the visible widgets relative to the total length of all widgets.
			const double ThumbSizeFraction = InGeometry.GetLocalSize().Y / LengthTotal;
			const double OffsetFraction = LengthScrolled / LengthTotal;
			this->ScrollBar->SetState((float) OffsetFraction, (float) ThumbSizeFraction);
		}
		else
		{
			// The thumb should be disabled.
			const double ThumbSizeFraction = 1;
			const double OffsetFraction = 0;
			this->ScrollBar->SetState((float) OffsetFraction, (float) ThumbSizeFraction);
		}
	}

	// Sets the total length (caching optimization).
	void UpdateLength()
	{
		TotalLength = 0.f;

		const TArrayView<const ItemType> Items = this->GetItems();
		if (Items.Num() > 0)
		{
			float DefaultHeight = GetDefaultLengthOfWidget();

			for (auto& Item : Items)
			{
				if (!TListTypeTraits<ItemType>::IsPtrValid(Item))
				{
					// Don't count length for invalid items
					continue;
				}

				if (const float* Height = ItemToLengthMap.Find(Item))
				{
					TotalLength += *Height;
				}
				else
				{
					TotalLength += DefaultHeight;
				}
			}
		}
	}

	// Gets the length of a widget, given an item.
	float GetWidgetLengthOfFromItem(const ItemType& Item) const
	{
		if (const TSharedPtr<ITableRow> WidgetEntry = this->WidgetGenerator.GetWidgetForItem(Item))
		{
			const TSharedRef<SWidget> Widget = WidgetEntry->AsWidget();
			const FVector2D WidgetSize = Widget->GetCachedGeometry().GetAbsoluteSize();
			return this->Orientation == EOrientation::Orient_Vertical ?
				static_cast<float>(WidgetSize.Y) :
				static_cast<float>(WidgetSize.X);
		}
		return 0.f;
	}

	// Gets the default, unexpended, length of a widget.
	float GetDefaultLengthOfWidget()
	{
		if (DefaultLength == 0.f)
		{
			const TArrayView<const ItemType> Items = this->GetItems();
			if (Items.Num() > 0)
			{
				for (auto& Item : Items)
				{
					if (bool* Value = ItemToExpandedMap.Find(Item))
					{
						bool bExpanded = *Value;
						if (!bExpanded)
						{
							DefaultLength = ItemToLengthMap[Item];
							break;
						}
					}
					else
					{
						float Length = GetWidgetLengthOfFromItem(Item);
						if (Length > 0.f)
						{
							DefaultLength = Length;
							break;
						}
					}
				}
			}
		}
		return DefaultLength;
	}

	// Gets the length of a single widget.
	float GetAbsoluteLengthOfWidgetFromItem(const ItemType& Item)
	{
		if (float* Value = ItemToLengthMap.Find(Item))
		{
			return *Value;
		}
		else
		{
			return GetDefaultLengthOfWidget();
		}
	}

	// Gets the length of all widgets combined.
	float GetAbsoluteLengthOfWidgetsTotal()
	{
		return TotalLength;
	}

protected:
	TMap<ItemType, bool, FDefaultSetAllocator> ItemToExpandedMap;
	TMap<ItemType, float, FDefaultSetAllocator> ItemToLengthMap;

	float DefaultLength = 0.f;
	float TotalLength = 0.f;
};