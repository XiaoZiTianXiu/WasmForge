// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioInsightsStyle.h"
#include "Filters/FilterBase.h"
#include "Filters/SBasicFilterBar.h"

namespace UE::Audio::Insights
{
	template<typename EnumType>
	class SAudioFilterBar : public SBasicFilterBar<EnumType>
	{
	public:
		using FOnFilterChanged = typename SBasicFilterBar<EnumType>::FOnFilterChanged;

		SLATE_BEGIN_ARGS(SAudioFilterBar)
			: _UseSectionsForCategories(true)
			, _bResetChecksAll(false)
		{}
			SLATE_ARGUMENT(TArray<TSharedRef<FFilterBase<EnumType>>>, CustomFilters)
			SLATE_ARGUMENT(bool, UseSectionsForCategories)
			SLATE_ARGUMENT(bool, bResetChecksAll)
			SLATE_EVENT(SAudioFilterBar<EnumType>::FOnFilterChanged, OnFilterChanged)
			SLATE_EVENT(FSimpleDelegate, OnFilterMenuClosed)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			bResetChecksAll    = InArgs._bResetChecksAll;
			OnFilterMenuClosed = InArgs._OnFilterMenuClosed;

			typename SBasicFilterBar<EnumType>::FArguments Args;
			Args._OnFilterChanged = InArgs._OnFilterChanged;
			Args._CustomFilters = InArgs._CustomFilters;

			SBasicFilterBar<EnumType>::Construct(Args
				.CanChangeOrientation(false)
				.FilterBarLayout(EFilterBarLayout::Horizontal)
				.UseSectionsForCategories(InArgs._UseSectionsForCategories)
			);

			if (bResetChecksAll)
			{
				CheckAllFilters();
			}
		}

		TSharedRef<SWidget> MakeFilterMenuButton()
		{
			TSharedPtr<SLayeredImage> FilterImage = SNew(SLayeredImage)
				.Image(FAppStyle::Get().GetBrush("Icons.Filter"))
				.ColorAndOpacity(FSlateColor::UseForeground());

			FilterImage->AddLayer(TAttribute<const FSlateBrush*>::CreateSP(this, &SAudioFilterBar::GetFilterBadgeIcon));

			return SNew(SComboButton)
				.ComboButtonStyle(&FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("SimpleComboButtonWithIcon"))
				.ForegroundColor(FSlateColor::UseStyle())
				.ToolTipText(NSLOCTEXT("AudioInsights", "AudioFilterBar_FilterMenu", "Filter by event category"))
				.OnGetMenuContent_Lambda([this]() -> TSharedRef<SWidget> { return MakeAddFilterMenu(); })
				.OnMenuOpenChanged_Lambda([this](bool bIsOpen)
				{
					if (!bIsOpen)
					{
						OnFilterMenuClosed.ExecuteIfBound();
					}
				})
				.ContentPadding(FMargin(1.0f, 0.0f))
				.CollapseMenuOnParentFocus(true)
				.ButtonContent()
				[
					FilterImage.ToSharedRef()
				];
		}

		void AddFilter(TSharedRef<FFilterBase<EnumType>> InFilter)
		{
			SBasicFilterBar<EnumType>::AddFilter(InFilter);

			if (bResetChecksAll)
			{
				SBasicFilterBar<EnumType>::SetFilterCheckState(InFilter, ECheckBoxState::Checked);
			}
		}

		void DeleteCategory(const TSharedRef<FFilterCategory> InCategory)
		{
			SBasicFilterBar<EnumType>::AllFilterCategories.Remove(InCategory);
		}

		void DeleteFromFilter(const TSharedRef<FFilterBase<EnumType>> InFilter)
		{
			SBasicFilterBar<EnumType>::SetFilterCheckState(InFilter, ECheckBoxState::Unchecked);
			SBasicFilterBar<EnumType>::AllFrontendFilters.Remove(InFilter);
		}

		virtual void RemoveAllFilters() override
		{
			if (bResetChecksAll)
			{
				CheckAllFilters();
			}
			else
			{
				SBasicFilterBar<EnumType>::RemoveAllFilters();
			}
		}

	protected:
		virtual TSharedRef<SWidget> MakeAddFilterMenu() override
		{
			TObjectPtr<UToolMenus> ToolsMenus = UToolMenus::Get();

			if (ToolsMenus == nullptr)
			{
				return SNullWidget::NullWidget;
			}

			const FName FilterMenuName = "FilterBar.FilterMenu";

			if (!ToolsMenus->IsMenuRegistered(FilterMenuName))
			{
				const TObjectPtr<UToolMenu> ToolMenu = ToolsMenus->RegisterMenu(FilterMenuName);

				ToolMenu->bShouldCloseWindowAfterMenuSelection = true;
				ToolMenu->bCloseSelfOnly = true;

				ToolMenu->AddDynamicSection(NAME_None, FNewToolMenuDelegate::CreateLambda([](UToolMenu* InMenu)
				{
					if (const TObjectPtr<UFilterBarContext> FilterBarContext = InMenu->FindContext<UFilterBarContext>())
					{
						FilterBarContext->PopulateFilterMenu.ExecuteIfBound(InMenu);
						FilterBarContext->OnExtendAddFilterMenu.ExecuteIfBound(InMenu);
					}
				}));
			}

			TObjectPtr<UFilterBarContext> FilterBarContext = NewObject<UFilterBarContext>();

			FilterBarContext->PopulateFilterMenu = FOnPopulateAddFilterMenu::CreateSP(this, &SAudioFilterBar::PopulateAddFilterMenu);
			FilterBarContext->OnExtendAddFilterMenu = SBasicFilterBar<EnumType>::OnExtendAddFilterMenu;

			FToolMenuContext ToolMenuContext(FilterBarContext);

			return ToolsMenus->GenerateWidget(FilterMenuName, ToolMenuContext);
		}

		void PopulateAddFilterMenu(UToolMenu* InMenu)
		{
			SBasicFilterBar<EnumType>::PopulateCommonFilterSections(InMenu);
			PopulateCustomFilters(InMenu);
		}

		void PopulateCustomFilters(UToolMenu* InMenu)
		{
			if (SBasicFilterBar<EnumType>::bUseSectionsForCategories)
			{
				for (const TSharedPtr<FFilterCategory>& Category : SBasicFilterBar<EnumType>::AllFilterCategories)
				{
					if (!Category.IsValid())
					{
						continue;
					}

					FToolMenuSection& Section = InMenu->AddSection(*Category->Title.ToString(), Category->Title);

					for (const TSharedRef<FFilterBase<EnumType>>& FrontendFilter : SBasicFilterBar<EnumType>::AllFrontendFilters)
					{
						if (FrontendFilter->GetCategory() == Category)
						{
							Section.AddMenuEntry(
								NAME_None,
								FrontendFilter->GetDisplayName(),
								FrontendFilter->GetToolTipText(),
								FSlateStyle::Get().CreateIcon(FrontendFilter->GetIconName()),
								FUIAction(
									FExecuteAction::CreateSP(const_cast<SAudioFilterBar*>(this), &SAudioFilterBar::FrontendFilterClicked, FrontendFilter),
									FCanExecuteAction(),
									FIsActionChecked::CreateSP(this, &SAudioFilterBar::IsFrontendFilterInUse, FrontendFilter)),
								EUserInterfaceActionType::ToggleButton
							);
						}
					}
				}
			}
			else
			{
				SBasicFilterBar<EnumType>::PopulateCustomFilters(InMenu);
			}
		}

	private:
		void CheckAllFilters()
		{
			for (const TSharedRef<FFilterBase<EnumType>>& FrontendFilter : SBasicFilterBar<EnumType>::AllFrontendFilters)
			{
				SBasicFilterBar<EnumType>::SetFilterCheckState(FrontendFilter, ECheckBoxState::Checked);
			}
		}

		const FSlateBrush* GetFilterBadgeIcon() const
		{
			if (bResetChecksAll)
			{
				TSharedPtr<TFilterCollection<EnumType>> ActiveFilters = const_cast<SAudioFilterBar*>(this)->SBasicFilterBar<EnumType>::GetAllActiveFilters();

				const int32 NumActive = ActiveFilters.IsValid() ? ActiveFilters->Num() : 0;
				const int32 NumTotal  = SBasicFilterBar<EnumType>::AllFrontendFilters.Num();

				const bool bIsPartiallyFiltered = NumActive > 0 && NumActive < NumTotal;

				return bIsPartiallyFiltered ? FAppStyle::Get().GetBrush("Icons.BadgeModified") : nullptr;
			}

			return SBasicFilterBar<EnumType>::GetFilterBadgeIcon();
		}

		bool bResetChecksAll = false;
		FSimpleDelegate OnFilterMenuClosed;
	};
} // namespace UE::Audio::Insights
