// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class FName;
class IDetailsView;
class SWidget;
class UToolMenu;

namespace UE::Sequencer::ToolableTimeline
{
	struct FMouseInputData;
	class FToolableTimeline;
}

namespace UE::Sequencer::ToolableTimeline
{

/** Context menu displayed when right-clicking on the timeline area */
class FToolableTimelineMenu
{
public:
	static const FName MenuName;

	static TSharedRef<SWidget> GenerateWidget(const FMouseInputData& InMouseInput);

	static void RegisterMenu();

protected:
	static void PopulateMenu(UToolMenu* const InMenu);

	static void AddPlaybackRangeSection(UToolMenu* const InMenu);
	static void AddSelectionRangeSection(UToolMenu* const InMenu);
	static void AddParentChainSection(UToolMenu* const InMenu);
	/** @return True when the click resolved to a single mark and that mark is now the selection */
	static bool AddMarkedFramesSection(UToolMenu* const InMenu);
	static void AddMarkedFrameRangesSection(UToolMenu* const InMenu, const bool bInSelectMarkRangeUnderMouse);
	static void AddMarkedFramesAndRangesSection(UToolMenu* const InMenu);

	static void AddEditSection(UToolMenu* const InMenu);
	static void AddGeneralSection(UToolMenu* const InMenu);
	static void AddKeyDisplaySection(UToolMenu* const InMenu);
	static void AddSnapSection(UToolMenu* const InMenu);
	static void AddSettingsSection(UToolMenu* const InMenu);

	static TSharedRef<IDetailsView> CreateSettingsDetailsView(const TSharedRef<FToolableTimeline>& InTimeline);

	static TSharedPtr<FToolableTimeline> GetTimelineFromMenu(UToolMenu* const InMenu);
};

} // namespace UE::Sequencer::ToolableTimeline
