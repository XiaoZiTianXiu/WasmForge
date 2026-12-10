// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

class SGridPanel;
class SVerticalBox;

struct FWidgetFinderQuerySyntaxCategoryInfo;
struct FWidgetFinderQuerySyntaxTermInfo;

namespace UE::WidgetFinder::Private::Widgets
{
	/**
	 * Read-only reference for the query grammar: every registered term by category, under a filter box.
	 * Opened from the panel's options menu.
	 *
	 * Rendered from Query::BuildQuerySyntax, the same catalog the GetQuerySyntax tool serves.
	 * It cannot drift from the parser, and terms other modules register appear with no change here.
	 * Reads only the static registry, so it populates whether or not the service runs.
	 */
	class SDocumentation : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDocumentation) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);

		/**
		 * Shows the reference in its own window, or focuses the one already open. A window rather than a dock
		 * tab so it behaves identically under -game and in a cooked build, where there is no docking host.
		 */
		static void Open();

		/** Close the window this widget owns, if any. Called as the module unloads. */
		static void Close();

	private:
		/** Rebuild every category section against the current filter. */
		void RebuildSections();

		void HandleFilterTextChanged(const FText& NewText);

		/** One category's expandable section, or null when the filter leaves it with no terms. */
		TSharedPtr<SWidget> BuildCategorySection(const FWidgetFinderQuerySyntaxCategoryInfo& Category) const;

		/** The Term, Aliases and Description headings and their rule, above a category's terms. */
		void AddColumnHeadings(const TSharedRef<SGridPanel>& Grid, int32& InOutRow) const;

		/** Add one term's row, advancing InOutRow past it. */
		void AddTermRow(const TSharedRef<SGridPanel>& Grid, int32& InOutRow, const FWidgetFinderQuerySyntaxTermInfo& Term) const;

		/** Does the term match the filter on its name, aliases, signature or description? */
		bool PassesFilter(const FWidgetFinderQuerySyntaxTermInfo& Term) const;

		/** Current filter text, matched case-insensitively. Empty shows the whole grammar. */
		FString Filter;

		/** The per-category sections, refilled by RebuildSections. */
		TSharedPtr<SVerticalBox> SectionsBox;
	};
}
