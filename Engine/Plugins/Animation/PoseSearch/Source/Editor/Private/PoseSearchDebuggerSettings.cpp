// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearchDebuggerSettings.h"
#include "Misc/CoreDelegates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PoseSearchDebuggerSettings)

UPoseSearchDebuggerConfig::UPoseSearchDebuggerConfig()
{
	// Ensure we save settings on exit.
	FCoreDelegates::OnPreExit.AddLambda([]()
	{
		if (UPoseSearchDebuggerConfig* Config = GetMutableDefault<UPoseSearchDebuggerConfig>())
		{
			Config->SaveConfig();
		}
	});
}

UPoseSearchDebuggerConfig& UPoseSearchDebuggerConfig::Get()
{
	UPoseSearchDebuggerConfig* MutableCDO = GetMutableDefault<UPoseSearchDebuggerConfig>();
	check(MutableCDO != nullptr)
	
	return *MutableCDO;
}
