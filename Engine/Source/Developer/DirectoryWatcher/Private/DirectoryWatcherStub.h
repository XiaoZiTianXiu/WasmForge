// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDirectoryWatcher.h"


class FDirectoryWatcherStub : public IDirectoryWatcher
{
public:
	FDirectoryWatcherStub() = default;
	virtual ~FDirectoryWatcherStub() = default;

	virtual bool RegisterDirectoryChangedCallback_Handle (const FString& Directory, const FDirectoryChanged& InDelegate, FDelegateHandle& OutHandle, uint32 Flags) override { return false; }
	virtual bool UnregisterDirectoryChangedCallback_Handle(const FString& Directory, FDelegateHandle InHandle) override { return false; }
	virtual void Tick (float DeltaSeconds) override { }
	virtual bool DumpStats() override { return false; }
};

typedef FDirectoryWatcherStub FDirectoryWatcher;
