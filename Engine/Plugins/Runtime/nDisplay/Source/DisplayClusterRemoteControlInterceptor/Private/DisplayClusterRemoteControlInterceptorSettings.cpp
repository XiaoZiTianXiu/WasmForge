// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterRemoteControlInterceptorSettings.h"

#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// Overrides UDisplayClusterRemoteControlInterceptorSettings::bInterceptOnPrimaryOnly when set (ini or command line)
static TAutoConsoleVariable<int32> CVarInterceptOnPrimaryOnly(
	TEXT("nDisplay.RemoteControlInterceptor.PrimaryOnly"),
	1,
	TEXT("RemoteControl commands interception location. Overrides the project setting when set.\n")
	TEXT("0 : All nodes\n")
	TEXT("1 : Primary only\n")
	,
	ECVF_ReadOnly
);

UDisplayClusterRemoteControlInterceptorSettings::UDisplayClusterRemoteControlInterceptorSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("nDisplay Remote Control Interception");
}

bool UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveInterceptOnPrimaryOnly()
{
	// The console variable overrides the setting only if something set it (its default comes from its constructor)
	const uint32 SetBy = static_cast<uint32>(CVarInterceptOnPrimaryOnly->GetFlags()) & static_cast<uint32>(ECVF_SetByMask);
	if (SetBy != static_cast<uint32>(ECVF_SetByConstructor))
	{
		return CVarInterceptOnPrimaryOnly.GetValueOnGameThread() == 1;
	}

	return GetDefault<UDisplayClusterRemoteControlInterceptorSettings>()->bInterceptOnPrimaryOnly;
}

bool UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveForceApplyResponse()
{
	return FParse::Param(FCommandLine::Get(), TEXT("ClusterForceApplyResponse"))
		|| GetDefault<UDisplayClusterRemoteControlInterceptorSettings>()->bForceApplyResponse;
}

#if WITH_EDITOR
void UDisplayClusterRemoteControlInterceptorSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Script edits (edit_property) persist like edits in Project Settings
	TryUpdateDefaultConfigFile();
}
#endif
