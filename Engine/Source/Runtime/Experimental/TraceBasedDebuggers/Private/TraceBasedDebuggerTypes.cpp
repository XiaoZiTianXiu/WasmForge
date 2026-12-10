// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceBasedDebuggerTypes.h"

#include "Misc/App.h"

DEFINE_LOG_CATEGORY(LogTraceBasedDebuggers)

EBuildTargetType UE::TraceBasedDebuggers::GetBuildTargetType()
{
	// Using IsRunning* helpers to handle cases where the editor is launched with -server, -client, -game
	EBuildTargetType TargetType;
	if (IsRunningDedicatedServer())
	{
		TargetType = EBuildTargetType::Server;
	}
	else if (IsRunningClientOnly())
	{
		TargetType = EBuildTargetType::Client;
	}
	else if (IsRunningGame())
	{
		TargetType = EBuildTargetType::Game;
	}
	else
	{
		TargetType = FApp::GetBuildTargetType();
	}
	return TargetType;
}
