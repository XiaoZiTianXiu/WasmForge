// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"

class IDetailsView;
class UInteractiveTool;

DECLARE_DELEGATE_OneParam(FOnModelessPropertiesButtonPressed, bool);

#define UE_API MODELESSTOOLS_API

/**
 * Horizontal quick-settings bar for a modeless tool.
 *
 * The body is composed by UE::ModelessTools::MakeQuickSettingsView, which
 * enumerates rows tagged FPropertySetObjectTag in the editor data storage
 * and renders the per-row FQuickSettingsPropertyListColumn entries. This
 * widget owns the surrounding chrome (the Properties toggle and the
 * separator + tool completion buttons on the right).
 */
class SModelessToolQuickSettings : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SModelessToolQuickSettings) {}
		SLATE_ARGUMENT(TSharedPtr<SWidget>, ToolShutdownButtons)
	SLATE_END_ARGS()

	SModelessToolQuickSettings() {}

	UE_API void Construct(const FArguments& InArgs);

	/** Rebuild the bar for the newly active tool. */
	UE_API void SetActiveTool(UInteractiveTool* Tool);

	/** Provide the IDetailsView so the properties toggle can show/hide it. */
	void SetDetailsView(const TSharedPtr<IDetailsView>& InDetailsView) { DetailsView = InDetailsView; }

	/** Delegate fired when the "Properties" toggle is pressed. */
	FOnModelessPropertiesButtonPressed OnPropertiesButtonPressed;

	bool ShowingDetailsView() const { return bCurrentlyShowingDetailsView; }
	void SetShowingDetailsView(bool bShow) { bCurrentlyShowingDetailsView = bShow; }

	/** Number of quick-settings property widgets currently displayed for the active tool. */
	int32 GetQuickSettingsPropertyCount() const { return QuickSettingsPropertyCount; }

private:
	TSharedPtr<SHorizontalBox> Container;

	TSharedPtr<IDetailsView> DetailsView = nullptr;
	TSharedPtr<SWidget> ToolShutdownButtons;

	/**
	 * Drives the properties panel's visibility. Toggled by the "Properties"
	 * button at the left of the bar. Defaults to true so the panel is visible
	 * the first time a tool starts; user toggle persists across tool changes.
	 */
	bool bCurrentlyShowingDetailsView = true;
	UInteractiveTool* ActiveTool = nullptr;

	/**
	 * Cached count of QuickSettings property widgets the active tool
	 * contributes to the bar. Read by visibility predicates (QS bar shown vs
	 * hidden, sectioned-embedded buttons shown vs hidden).
	 */
	int32 QuickSettingsPropertyCount = 0;
};

#undef UE_API
