// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/UnrealString.h"
#include "Modules/ModuleManager.h"

class FPixelStreamingServersModule : public IModuleInterface
{
public:
	virtual ~FPixelStreamingServersModule() = default;
	virtual void StartupModule() override;

public:
	static FPixelStreamingServersModule& Get();

private:
	FThreadSafeCounter NextGeneratedPort = 0;

};