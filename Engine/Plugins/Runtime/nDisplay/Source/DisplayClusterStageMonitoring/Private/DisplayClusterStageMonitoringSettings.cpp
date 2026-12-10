// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterStageMonitoringSettings.h"

#include "Misc/CommandLine.h"

UDisplayClusterStageMonitoringSettings::UDisplayClusterStageMonitoringSettings()
{
	int32 CommandLineEnableHitchVar = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-EnableDisplayClusterNvidiaHitchDetect="), CommandLineEnableHitchVar))
	{
		CommandLineEnableNvidiaHitch = CommandLineEnableHitchVar == 1 ? true : false;
	}

	if (FParse::Value(FCommandLine::Get(), TEXT("-EnableDisplayClusterDWMHitchDetect="), CommandLineEnableHitchVar))
	{
		CommandLineEnableDWMHitch = CommandLineEnableHitchVar == 1 ? true : false;
	}
}

FName UDisplayClusterStageMonitoringSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

#if WITH_EDITOR
FText UDisplayClusterStageMonitoringSettings::GetSectionText() const
{
	return NSLOCTEXT("nDisplayPlugin", "nDisplayStageMonitoring", "nDisplay Stage Monitoring");
}

void UDisplayClusterStageMonitoringSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// The Settings window saves on its own; script edits only reach the ini through this
	SaveConfig();
}
#endif

bool UDisplayClusterStageMonitoringSettings::ShouldEnableNvidiaWatchdog() const
{
	if (CommandLineEnableNvidiaHitch.IsSet())
	{
		return CommandLineEnableNvidiaHitch.GetValue();
	}

	return bEnableNvidiaHitchDetection;
}

bool UDisplayClusterStageMonitoringSettings::ShouldEnableDWMWatchdog() const
{
	if (CommandLineEnableDWMHitch.IsSet())
	{
		return CommandLineEnableDWMHitch.GetValue();
	}

	return bEnableDWMHitchDetection;
}

