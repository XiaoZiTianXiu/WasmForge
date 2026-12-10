// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

class FPixelStreaming2ServersModule : public IModuleInterface
{
public:
	virtual ~FPixelStreaming2ServersModule() = default;
	virtual void StartupModule() override;

public:
	static FPixelStreaming2ServersModule& Get();

};