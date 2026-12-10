// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/SCompoundWidget.h"

class UInteractiveTool;
class UInteractiveToolsContext;
class IDetailsView;
namespace UE::ModelessTools { class SModelessSectionedDetailsView; }

#define UE_API MODELESSTOOLS_API

/**
 * Selects which property-panel layout the modeless tool framework presents.
 *
 * Mirrors the value range of MeshTerrainMode.DetailsViewStyle.
 */
enum class EModelessDetailsViewStyle : uint8
{
	/** Sectioned details view with section/category tabs. Cvar value 0. */
	Sectioned = 0,
	/** Full IDetailsView showing every property of the active tool. Cvar value 1. */
	Full = 1,
};

/**
 * Full properties panel for the active modeless tool.
 *
 * Hosts both an SModelessSectionedDetailsView and a vanilla IDetailsView
 * side by side; the ModelessTools.DetailsViewStyle cvar selects which is
 * visible. Visibility is wired through TAttribute lambdas so the cvar can
 * be toggled at runtime without recreating the panel.
 */
class SModelessToolPropertiesPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SModelessToolPropertiesPanel) {}
		/** Tools-context plumbed through to the sectioned-view embedded completion buttons. */
		SLATE_ARGUMENT(TWeakObjectPtr<UInteractiveToolsContext>, ToolsContext)
		/** Visibility of the sectioned-view embedded completion-button row. */
		SLATE_ATTRIBUTE(EVisibility, CompletionButtonVisibility)
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs);

	UE_API void SetActiveTool(UInteractiveTool* Tool);
	UE_API void ClearActiveTool();
	UE_API void RefreshProperties();

	/** Read the ModelessTools.DetailsViewStyle cvar and return the typed mode. */
	static UE_API EModelessDetailsViewStyle GetDetailsViewStyle();

private:
	TSharedPtr<UE::ModelessTools::SModelessSectionedDetailsView> SectionedDetailsView;
	TSharedPtr<IDetailsView> FullDetailsView;
	TWeakObjectPtr<UInteractiveTool> WeakActiveTool;
};

#undef UE_API
