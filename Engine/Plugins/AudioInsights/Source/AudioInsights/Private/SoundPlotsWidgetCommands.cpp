// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SoundPlotsWidgetCommands.h"

#include "AudioInsightsStyle.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"

#define LOCTEXT_NAMESPACE "AudioInsights"

namespace UE::Audio::Insights
{
	FSoundPlotsWidgetCommands::FSoundPlotsWidgetCommands()
		: TCommands<FSoundPlotsWidgetCommands>("SoundPlotsWidgetCommands", LOCTEXT("SoundPlotsWidgetCommands_ContextDescText", "Sound Plots Widget Commands"), NAME_None, UE::Audio::Insights::FSlateStyle::GetStyleName())
	{
	}

	void FSoundPlotsWidgetCommands::RegisterCommands()
	{
		UI_COMMAND(ResetInspectTimestampPlots, "Reset Inspect Timestamp Plots", "Resumes gathering the latest audio data and auto-scrolling in the Plots tab if previously paused.", EUserInterfaceActionType::Button, FInputChord(EKeys::Escape));
	}

} // namespace UE::Audio::Insights

#undef LOCTEXT_NAMESPACE
