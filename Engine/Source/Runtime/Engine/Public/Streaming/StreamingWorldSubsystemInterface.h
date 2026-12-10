// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "StreamingWorldSubsystemInterface.generated.h"

/** Interface for world subsystems that require an update for streaming (called by UWorld::InternalUpdateStreamingState) */
UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class UStreamingWorldSubsystemInterface : public UInterface
{
	GENERATED_BODY()
};

class IStreamingWorldSubsystemInterface
{
	GENERATED_BODY()

public:

	virtual void OnUpdateStreamingState() { }
	virtual void OnFlushStreaming() {}
};
