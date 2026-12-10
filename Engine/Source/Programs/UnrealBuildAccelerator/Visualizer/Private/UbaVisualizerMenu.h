// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "UbaVisualizer.h"

namespace uba
{
	enum VisualizerMenuCommand : u32
	{
		Popup_LayerFirst = 1000,
		Popup_LayerLast = Popup_LayerFirst + Visualizer::VisualizerFlag_Count - 1,
		Popup_ExpandAll, Popup_CollapseAll, Popup_ToggleSession, Popup_MinimalPanel,
		Popup_PinDetails, Popup_AnimatePanel, Popup_GraphCompact, Popup_GraphMedium,
		Popup_GraphLarge, Popup_GraphTall, Popup_Help, Popup_Overview, Popup_PinTrace,
		Popup_BuildStats,
		Popup_CopySessionInfo = 3, Popup_CopyProcessInfo, Popup_CopyProcessLog,
		Popup_CopyProcessBreadcrumbs, Popup_CopyWorkInfo, Popup_Replay, Popup_Pause,
		Popup_Play, Popup_JumpToEnd,
		#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) Popup_##name,
		UBA_VISUALIZER_FLAGS2
		#undef UBA_VISUALIZER_FLAG
		Popup_IncreaseFontSize, Popup_DecreaseFontSize, Popup_SaveAs,
		Popup_SaveSettings, Popup_OpenSettings, Popup_Quit,
		Popup_TooltipOpen = 2000, Popup_TooltipCopyPath, Popup_TooltipCopySelection,
		Popup_TooltipCopyAll, Popup_TooltipSelectAll,
		Popup_TraceFirst = 3000,
	};
	struct VisualizerMenuItem
	{
		TString text; // Empty is a separator; dynamic trace labels are owned by the menu.
		u32 command = 0;
		bool checked = false, enabled = true, radio = false;
		Vector<VisualizerMenuItem> children;
	};
	enum class VisualizerMenuKind : u8 { Context, View, Options, Traces };
	// Constructed only when a menu opens; both native frontends use the same groups.
	Vector<VisualizerMenuItem> BuildVisualizerMenu(Visualizer& visualizer, VisualizerMenuKind kind);
}
