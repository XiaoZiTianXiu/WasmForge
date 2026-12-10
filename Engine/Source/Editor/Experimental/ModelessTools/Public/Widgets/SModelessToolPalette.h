// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::ModelessTools { struct FModelessPaletteEntry; struct FModelessPaletteNode; }
class FUICommandList;
class SVerticalBox;
class SWidget;
class UInteractiveToolsContext;
class UModelessToolPaletteContextObject;

#define UE_API MODELESSTOOLS_API

/**
 * Tabbed palette widget driven by a tree of FModelessPaletteNode held on the
 * UModelessToolPaletteContextObject (in the tools context's
 * ContextObjectStore). Top-level tabs render as a tab strip; each tab's
 * children render as collapsible sections; sections may recurse for nested
 * grouping.
 *
 * Visual identity mirrors the MeshTerrainMode submode palette (light tab strip
 * over dark tool list); this widget is the standalone modeless equivalent and
 * does not depend on UToolMenus to render its content.
 *
 * Layout cases:
 *  - 0 top-level tabs: collapsed.
 *  - 1 top-level tab:  tab strip + tool list (consistent with reference).
 *  - >= 2 top-level tabs: tab strip + tool list.
 */
class SModelessToolPalette : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SModelessToolPalette)
		: _ToolsContext(nullptr)
	{}
		/** The tools context whose UModelessToolPaletteContextObject drives this palette. */
		SLATE_ARGUMENT(UInteractiveToolsContext*, ToolsContext)
	SLATE_END_ARGS()

	UE_API SModelessToolPalette();
	UE_API virtual ~SModelessToolPalette() override;

	UE_API void Construct(const FArguments& InArgs);

	/** Returns true if the palette currently has at least one tab to render. */
	UE_API bool HasAnyTabs() const;

	/**
	 * Slate input override -- on key press, route through the active tab's
	 * command list (and any nested sections') BFS-walked at the context
	 * object. Non-active tab hotkeys are ignored.
	 */
	UE_API virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:

	/** Resolve UModelessToolPaletteContextObject from the tools context, or null. */
	UModelessToolPaletteContextObject* ResolvePaletteContext() const;

	/** Re-read the tree from the context object and rebuild the widget tree. */
	void RefreshFromContext();

	/** Rebuild ChildSlot from the current tab list and ActiveTabIndex. */
	void RebuildLayout();

	/**
	 * Append the visual rows for one node (its Entries first, then a section
	 * header + recursive content for each Child) into TargetList. IndentLevel
	 * grows the left padding for nested sections.
	 */
	void AppendNodeRows(
		const TSharedRef<SVerticalBox>& TargetList,
		const UE::ModelessTools::FModelessPaletteNode& Node,
		int32 IndentLevel);

	/** Build a row for a single palette entry (button), or null if Command invalid. */
	TSharedPtr<SWidget> BuildEntryRow(const UE::ModelessTools::FModelessPaletteEntry& Entry, int32 IndentLevel);

	/** Build a collapsible section header + (if expanded) its contents recursively. */
	TSharedRef<SWidget> BuildSectionRow(const UE::ModelessTools::FModelessPaletteNode& SectionNode, int32 IndentLevel);

	/**
	 * Stable string key for ExpandedSubgroupsByName lookups -- DisplayName is
	 * the user-facing handle on a section and tracks 1:1 with the user's
	 * mental model.
	 */
	static FName MakeSectionKey(const UE::ModelessTools::FModelessPaletteNode& SectionNode);

	/** Weak ptr to the owning tools context. */
	TWeakObjectPtr<UInteractiveToolsContext> ToolsContextWeak;

	/** Currently-active tab index. INDEX_NONE if no tabs are present. */
	int32 ActiveTabIndex = INDEX_NONE;

	/** Subscription to the palette context object's OnTreeChanged delegate. */
	FDelegateHandle OnTreeChangedHandle;

	/**
	 * Per-section expand state keyed by FName-of-DisplayName. Default for a
	 * first-time-seen section is collapsed (false); persists for the lifetime
	 * of this widget instance across rebuilds.
	 */
	TMap<FName, bool> ExpandedSubgroupsByName;
};

#undef UE_API
