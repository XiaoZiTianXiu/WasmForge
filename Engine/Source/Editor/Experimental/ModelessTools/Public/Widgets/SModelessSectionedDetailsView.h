// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "CoreMinimal.h"
#include "Misc/Attribute.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"

class IDetailsView;
class IPropertyHandle;
class UClass;
class UInteractiveTool;
class UInteractiveToolsContext;

namespace UE::ModelessTools
{
	/**
	 * Sectioned details view for the active modeless tool.
	 *
	 * Hosts a single engine IDetailsView constructed once at Construct time
	 * and reconfigured across tool changes via SetActiveTool / ClearActiveTool.
	 * Per-tool widget overrides are injected through a per-class
	 * IDetailCustomization adapter (FModelessSectionedDetailCustomization),
	 * registered into the IDetailsView's instanced-class layout map.
	 *
	 * Sections are filtered externally: an SHorizontalBox tab strip above the
	 * IDetailsView drives an ActiveSection FName, and the IDetailsView is
	 * configured with FDetailsViewArgs::ShouldForceHideProperty pointing at a
	 * lambda that consults FModelessDetailsSections to decide whether each
	 * property's category belongs to the active section.
	 *
	 * The deselected sentinel ActiveSection == NAME_None hides the IDetailsView
	 * via an SWidgetSwitcher that surfaces a placeholder STextBlock instead.
	 */
	class SModelessSectionedDetailsView : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SModelessSectionedDetailsView) {}
			/** Tools-context driving the embedded Accept/Cancel/Complete buttons. */
			SLATE_ARGUMENT(TWeakObjectPtr<UInteractiveToolsContext>, ToolsContext)
			/** Visibility of the embedded completion-button row. Caller decides the policy. */
			SLATE_ATTRIBUTE(EVisibility, CompletionButtonVisibility)
		SLATE_END_ARGS();

		SModelessSectionedDetailsView() {}

		void Construct(const FArguments& InArgs);

		/** Build (or rebuild) the widget contents to reflect the given active tool. */
		void SetActiveTool(UInteractiveTool* Tool);

		/** Tear down the body and render an empty container. */
		void ClearActiveTool();

		/** Rebuild the body (e.g. after OnPropertySetsModified). */
		void RefreshProperties();

		/** Currently-active section. NAME_None deselects, AllSectionsName shows all. */
		FName GetActiveSection() const { return ActiveSection; }

	private:
		/** Body used to filter the IDetailsView by section. */
		bool ShouldHideProperty(const TSharedRef<IPropertyHandle>& Handle) const;

		/** Update the tab strip slot to reflect the current section list. */
		void RebuildTabStrip();

		/** Update header label, register customizations, set objects on the IDetailsView. */
		void ApplyActiveTool();

		/** Unregister all per-class customizations registered for the previous tool. */
		void UnregisterCustomizations();

		/** Tab click handler: toggles ActiveSection and force-refreshes. */
		void OnTabClicked(FName SectionName);

		/** Read-only widget index for the SWidgetSwitcher. 0 = placeholder, 1 = details body. */
		int32 GetBodyWidgetIndex() const;

		TWeakObjectPtr<UInteractiveTool> WeakActiveTool;
		TWeakObjectPtr<UInteractiveToolsContext> WeakToolsContext;
		TAttribute<EVisibility> CompletionButtonVisibilityAttr;

		/** Cached display name of the active tool, surfaced in the header bar. */
		FText ActiveToolName;

		/** The single engine IDetailsView the panel renders. Constructed once. */
		TSharedPtr<IDetailsView> DetailsView;

		/** Tab strip slot host so we can rebuild it on tool change. */
		TSharedPtr<SHorizontalBox> TabStripBox;

		/** Currently-selected section tab. AllSectionsName is the All tab; NAME_None is deselected. */
		FName ActiveSection = FName(TEXT("All"));

		/**
		 * Set of UClass keys we have registered an instanced customization
		 * for via DetailsView->RegisterInstancedCustomPropertyLayout. Used
		 * to drive UnregisterInstancedCustomPropertyLayout exactly on tool
		 * change so the second tool's customizations don't stack on top of
		 * the first tool's.
		 */
		TSet<TWeakObjectPtr<UClass>> RegisteredCustomizationClasses;
	};
}

DECLARE_LOG_CATEGORY_EXTERN(LogModelessSectionedDetails, Log, All);
