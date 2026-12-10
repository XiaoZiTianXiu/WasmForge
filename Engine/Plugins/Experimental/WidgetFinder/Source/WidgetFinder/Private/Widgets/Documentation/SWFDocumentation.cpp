// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/Documentation/SWFDocumentation.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Internationalization/Internationalization.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateColor.h"
#include "Types/ISlateMetaData.h"
#include "UObject/Class.h"
#include "UObject/ReflectedTypeAccessors.h"
#include "Query/WFQuery.h"
#include "WFQueryTermTypes.h"
#include "WFTags.h"
#include "WFTypes.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SWFDocumentation"

namespace UE::WidgetFinder::Private::Widgets
{
	namespace Documentation
	{
		/** The open window, so a second Open focuses it instead of stacking a duplicate. */
		static TWeakPtr<SWindow> Window;

		/** Column widths, as fractions of the row. */
		static constexpr float TermColumnFill = 0.3f;
		static constexpr float AliasColumnFill = 0.2f;
		static constexpr float DescriptionColumnFill = 0.5f;

		/**
		 * Editable text over a text block, so the reference can be selected and copied into the search box,
		 * and read-only, so it reads the same. No context menu: it would open in a detached window outside
		 * this page's ignore-tagged subtree, which the store would then mirror.
		 */
		static TSharedRef<SWidget> MakeSelectableText(const FText& Text, const FSlateFontInfo& Font)
		{
			return SNew(SMultiLineEditableText)
				.Text(Text)
				.IsReadOnly(true)
				.AllowContextMenu(false)
				.AutoWrapText(true)
				.Font(Font);
		}

		static FSlateFontInfo GetProseFont()
		{
			return FCoreStyle::GetDefaultFontStyle("Regular", 9);
		}

		static FSlateFontInfo GetSignatureFont()
		{
			return FCoreStyle::GetDefaultFontStyle("Mono", 9);
		}

		static FSlateFontInfo GetAliasFont()
		{
			return FCoreStyle::GetDefaultFontStyle("Italic", 9);
		}

		/** A category's heading label: the enum's own display name, so a new category needs no table here. */
		static FText GetCategoryLabel(EWidgetFinderQueryTermCategory Category)
		{
			return StaticEnum<EWidgetFinderQueryTermCategory>()->GetDisplayNameTextByValue(static_cast<int64>(Category));
		}
	}

	void SDocumentation::Construct(const FArguments& InArgs)
	{
		// Excluded as the panel's own subtree is: the finder must not mirror its documentation.
		AddMetadata(MakeShared<FTagMetaData>(IgnoreWidgetTreeTag));

		// The legend above the sections. RebuildSections re-reads the catalog for the term rows themselves,
		// since the filter re-runs it.
		FWidgetFinderQuerySyntaxResponse Syntax;
		Query::BuildQuerySyntax(Syntax);

		ChildSlot
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("Brushes.Panel"))
			.Padding(16.0f)
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Heading", "Query syntax"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
				]

				// Outside the sections: the legend defines the tokens every signature is written in.
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 16.0f)
				[
					Documentation::MakeSelectableText(FText::FromString(Syntax.Description), Documentation::GetProseFont())
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 12.0f)
				[
					SNew(SSearchBox)
					.HintText(LOCTEXT("FilterHint", "Filter terms..."))
					.OnTextChanged(this, &SDocumentation::HandleFilterTextChanged)
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 12.0f)
				[
					SNew(SSeparator)
				]

				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SNew(SScrollBox)

					+ SScrollBox::Slot()
					[
						SAssignNew(SectionsBox, SVerticalBox)
					]
				]
			]
		];

		RebuildSections();
	}

	void SDocumentation::Open()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		if (const TSharedPtr<SWindow> ExistingWindow = Documentation::Window.Pin())
		{
			ExistingWindow->BringToFront();
			FSlateApplication::Get().SetKeyboardFocus(ExistingWindow);
			return;
		}

		const TSharedRef<SWindow> NewWindow = SNew(SWindow)
			.Title(LOCTEXT("WindowTitle", "Query Syntax Doc"))
			.ClientSize(FVector2f(900.0f, 700.0f))
			[
				SNew(SDocumentation)
			];

		// The page tags its own subtree; this covers the window chrome around it, which is ours too.
		NewWindow->AddMetadata(MakeShared<FTagMetaData>(IgnoreWidgetTreeTag));

		Documentation::Window = NewWindow;
		FSlateApplication::Get().AddWindow(NewWindow);
	}

	void SDocumentation::Close()
	{
		if (const TSharedPtr<SWindow> ExistingWindow = Documentation::Window.Pin())
		{
			ExistingWindow->RequestDestroyWindow();
		}
		Documentation::Window.Reset();
	}

	void SDocumentation::RebuildSections()
	{
		if (!SectionsBox.IsValid())
		{
			return;
		}

		SectionsBox->ClearChildren();

		// Re-read, not cached: at this size, flattening the catalog per keystroke costs nothing.
		FWidgetFinderQuerySyntaxResponse Syntax;
		Query::BuildQuerySyntax(Syntax);

		int32 SectionCount = 0;
		for (const FWidgetFinderQuerySyntaxCategoryInfo& Category : Syntax.Categories)
		{
			const TSharedPtr<SWidget> Section = BuildCategorySection(Category);
			if (Section.IsValid())
			{
				SectionsBox->AddSlot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 12.0f)
					[
						Section.ToSharedRef()
					];

				++SectionCount;
			}
		}

		if (SectionCount == 0)
		{
			SectionsBox->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 8.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("NoMatchingTerms", "No term matches the filter."))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				];
		}
	}

	void SDocumentation::HandleFilterTextChanged(const FText& NewText)
	{
		Filter = NewText.ToString().TrimStartAndEnd();
		RebuildSections();
	}

	TSharedPtr<SWidget> SDocumentation::BuildCategorySection(const FWidgetFinderQuerySyntaxCategoryInfo& Category) const
	{
		const TSharedRef<SGridPanel> Grid = SNew(SGridPanel)
			.FillColumn(0, Documentation::TermColumnFill)
			.FillColumn(1, Documentation::AliasColumnFill)
			.FillColumn(2, Documentation::DescriptionColumnFill);

		int32 Row = 0;
		AddColumnHeadings(Grid, Row);

		const int32 FirstTermRow = Row;
		for (const FWidgetFinderQuerySyntaxTermInfo& Term : Category.Terms)
		{
			if (PassesFilter(Term))
			{
				AddTermRow(Grid, Row, Term);
			}
		}

		if (Row == FirstTermRow)
		{
			return nullptr;
		}

		return SNew(SExpandableArea)
			.InitiallyCollapsed(false)
			.AreaTitle(Documentation::GetCategoryLabel(Category.Category))
			.AreaTitleFont(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			.AreaTitlePadding(FMargin(0.0f, 4.0f))
			.Padding(FMargin(16.0f, 8.0f, 8.0f, 16.0f))
			.BodyContent()
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 12.0f)
				[
					Documentation::MakeSelectableText(FText::FromString(Category.Description), Documentation::GetProseFont())
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					Grid
				]
			];
	}

	void SDocumentation::AddColumnHeadings(const TSharedRef<SGridPanel>& Grid, int32& InOutRow) const
	{
		auto AddHeading = [&Grid, &InOutRow](int32 Column, const FText& Label)
		{
			Grid->AddSlot(Column, InOutRow)
				.Padding(0.0f, 0.0f, 16.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(Label)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				];
		};

		AddHeading(0, LOCTEXT("ColumnTerm", "Term"));
		AddHeading(1, LOCTEXT("ColumnAliases", "Aliases"));
		AddHeading(2, LOCTEXT("ColumnDescription", "Description"));
		++InOutRow;

		Grid->AddSlot(0, InOutRow)
			.ColumnSpan(3)
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SSeparator)
				.Thickness(1.0f)
			];
		++InOutRow;
	}

	void SDocumentation::AddTermRow(const TSharedRef<SGridPanel>& Grid, int32& InOutRow, const FWidgetFinderQuerySyntaxTermInfo& Term) const
	{
		Grid->AddSlot(0, InOutRow)
			.Padding(0.0f, 4.0f, 16.0f, 4.0f)
			[
				Documentation::MakeSelectableText(FText::FromString(Term.Signature), Documentation::GetSignatureFont())
			];

		if (!Term.Aliases.IsEmpty())
		{
			Grid->AddSlot(1, InOutRow)
				.Padding(0.0f, 4.0f, 16.0f, 4.0f)
				[
					Documentation::MakeSelectableText(
						FText::FromString(FString::Join(Term.Aliases, TEXT(", "))),
						Documentation::GetAliasFont())
				];
		}

		Grid->AddSlot(2, InOutRow)
			.Padding(0.0f, 4.0f)
			[
				Documentation::MakeSelectableText(FText::FromString(Term.Description), Documentation::GetProseFont())
			];

		++InOutRow;
	}

	bool SDocumentation::PassesFilter(const FWidgetFinderQuerySyntaxTermInfo& Term) const
	{
		if (Filter.IsEmpty())
		{
			return true;
		}

		if (Term.Name.Contains(Filter) || Term.Signature.Contains(Filter) || Term.Description.Contains(Filter))
		{
			return true;
		}

		for (const FString& Alias : Term.Aliases)
		{
			if (Alias.Contains(Filter))
			{
				return true;
			}
		}

		return false;
	}
}

#undef LOCTEXT_NAMESPACE
