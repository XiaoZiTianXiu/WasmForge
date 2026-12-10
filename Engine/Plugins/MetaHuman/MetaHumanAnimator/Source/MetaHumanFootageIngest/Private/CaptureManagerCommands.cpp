// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerCommands.h"
#include "MetaHumanFootageRetrievalWindowStyle.h"

#define LOCTEXT_NAMESPACE "MetaHumanCaptureManagerCommands"

FCaptureManagerCommands::FCaptureManagerCommands()
	: TCommands<FCaptureManagerCommands>(TEXT("CaptureManager"),
		LOCTEXT("CaptureManagerCommandsContext", "CaptureManager Toolkit Context"),
		NAME_None,
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		FMetaHumanFootageRetrievalWindowStyle::Get().GetStyleSetName())
	    PRAGMA_ENABLE_DEPRECATION_WARNINGS
{}

void FCaptureManagerCommands::RegisterCommands()
{
	UI_COMMAND(Save, "Save", "Save imported assets for the currently selected source", EUserInterfaceActionType::Button, FInputChord{});
	UI_COMMAND(SaveAll, "Save All", "Save all imported assets", EUserInterfaceActionType::Button, FInputChord{});

	UI_COMMAND(Refresh, "Refresh", "Refresh Take View for this Capture Source", EUserInterfaceActionType::Button, FInputChord{});

	UI_COMMAND(StartStopCapture, "Start/Stop Capture", "Start/stop capturing on a remote device", EUserInterfaceActionType::ToggleButton, FInputChord{});
}

#undef LOCTEXT_NAMESPACE