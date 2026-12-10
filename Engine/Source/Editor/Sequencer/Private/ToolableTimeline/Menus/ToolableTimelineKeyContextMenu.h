// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class SWidget;

namespace UE::Sequencer::ToolableTimeline
{

struct FMouseInputData;

/**  */
class FToolableTimelineKeyContextMenu
{
public:
	static TSharedRef<SWidget> GenerateWidget(const FMouseInputData& InMouseInput);

protected:

};

} // namespace UE::Sequencer::ToolableTimeline
