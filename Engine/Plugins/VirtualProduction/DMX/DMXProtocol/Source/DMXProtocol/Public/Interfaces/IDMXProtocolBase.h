// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class DMXPROTOCOL_API IDMXProtocolBase
	: public TSharedFromThis<IDMXProtocolBase, ESPMode::ThreadSafe>
{
public:
	virtual ~IDMXProtocolBase() {}

	virtual bool Init() = 0;

	virtual bool Shutdown() = 0;

	virtual bool Tick(float DeltaTime) = 0;
};

