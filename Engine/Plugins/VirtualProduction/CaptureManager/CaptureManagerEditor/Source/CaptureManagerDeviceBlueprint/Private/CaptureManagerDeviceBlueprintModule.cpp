// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerDeviceBlueprintModule.h"

#include "CaptureManagerDeviceBlueprintLibrary.h"
#include "CaptureManagerDeviceSession.h"
#include "Modules/ModuleManager.h"

void FCaptureManagerDeviceBlueprintModule::StartupModule()
{
	ToolsetRegistration.Emplace(UCaptureManagerDeviceBlueprintLibrary::StaticClass());
}

void FCaptureManagerDeviceBlueprintModule::ShutdownModule()
{
	ToolsetRegistration.Reset();

	TArray<TStrongObjectPtr<UCaptureManagerDeviceSession>> Sessions;
	{
		FScopeLock Lock(&SessionsMutex);
		Sessions = MoveTemp(ActiveSessions);
	}
	for (TStrongObjectPtr<UCaptureManagerDeviceSession>& Session : Sessions)
	{
		Session->Disconnect();
	}
}

void FCaptureManagerDeviceBlueprintModule::RegisterSession(UCaptureManagerDeviceSession* Session)
{
	if (Session)
	{
		FScopeLock Lock(&SessionsMutex);
		ActiveSessions.Emplace(Session);
	}
}

void FCaptureManagerDeviceBlueprintModule::UnregisterSession(UCaptureManagerDeviceSession* Session)
{
	FScopeLock Lock(&SessionsMutex);
	ActiveSessions.RemoveAll([Session](const TStrongObjectPtr<UCaptureManagerDeviceSession>& Entry)
		{
			return Entry.Get() == Session;
		});
}

IMPLEMENT_MODULE(FCaptureManagerDeviceBlueprintModule, CaptureManagerDeviceBlueprint)
