// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureUtilsModule.h"

void FCaptureUtilsModule::StartupModule()
{
	TimerManager = MakeShared<UE::CaptureManager::FCaptureTimerManager>();
}

void FCaptureUtilsModule::ShutdownModule()
{
	TimerManager = nullptr;
}

TSharedRef<UE::CaptureManager::FCaptureTimerManager> FCaptureUtilsModule::GetTimerManager()
{
	return TimerManager.ToSharedRef();
}

IMPLEMENT_MODULE(FCaptureUtilsModule, CaptureUtils)
