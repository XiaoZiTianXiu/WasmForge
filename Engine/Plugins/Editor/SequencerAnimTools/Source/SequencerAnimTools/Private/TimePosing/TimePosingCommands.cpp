// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingCommands.h"

#define LOCTEXT_NAMESPACE "TimePosingCommands"

namespace UE::AIE::TimePosing
{
	void FTimePosingCommands::RegisterCommands()
	{
		UI_COMMAND(ActivateTimePosingTool,
			"Time Posing",
			"Apply transforms to a falloff-weighted range of keys instead of a single key.",
			EUserInterfaceActionType::RadioButton,
			FInputChord());

		UI_COMMAND(LinkToCurrentFrame,
			"Link Time Posing to Current Frame",
			"Slide the four Time Posing anchors with the current time, preserving the gaps between them.",
			EUserInterfaceActionType::RadioButton,
			FInputChord());

		UI_COMMAND(LinkAroundRange,
			"Link Time Posing Around Range",
			"Pin the outer anchors to the selection range, or the playback range if there is none. The middle anchors stay around the current time; dragging them sets their distance from it.",
			EUserInterfaceActionType::RadioButton,
			FInputChord());

		UI_COMMAND(KeepRangeFixed,
			"Keep Time Posing Range Fixed",
			"Leave the four Time Posing anchors where they were placed when the current time changes.",
			EUserInterfaceActionType::RadioButton,
			FInputChord());
	}
}

#undef LOCTEXT_NAMESPACE
