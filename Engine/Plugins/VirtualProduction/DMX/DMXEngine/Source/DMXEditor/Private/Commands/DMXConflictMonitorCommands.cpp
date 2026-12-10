// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commands/DMXConflictMonitorCommands.h"

#define LOCTEXT_NAMESPACE "DMXConflictMonitorCommands"

FDMXConflictMonitorCommands::FDMXConflictMonitorCommands()
	: TCommands<FDMXConflictMonitorCommands>(TEXT("DMXConflictMonitor"), LOCTEXT("DMXConflictMonitor", "DMX Conflict Monitor"), NAME_None, FAppStyle::GetAppStyleSetName())
{}

void FDMXConflictMonitorCommands::RegisterCommands()
{
	UI_COMMAND(StartScan, "Start Scan", "Scans DMX Output Ports for conflicts. Does not scan inputs.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(PauseScan, "Pause Scan", "Pauses scanning for DMX conflicts.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(ResumeScan, "Resume Scan", "Resumes scanning for DMX conflicts. ", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(StopScan, "Stop Scan", "Stops scanning for DMX conflicts.", EUserInterfaceActionType::Button, FInputChord());

	UI_COMMAND(ToggleAutoPause, "Auto Pause", "When active, the monitor pauses when a conflict was detected..", EUserInterfaceActionType::ToggleButton, FInputChord());
	UI_COMMAND(TogglePrintToLog, "Print to Log", "When active, prints conflicts to log. Only available when Auto Pause is enabled.", EUserInterfaceActionType::ToggleButton, FInputChord());
	UI_COMMAND(ToggleRunWhenOpened, "Run when opened", "When enabled, the monitor automatically starts when opened..", EUserInterfaceActionType::ToggleButton, FInputChord());
}

#undef LOCTEXT_NAMESPACE
