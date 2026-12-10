// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "Containers/TextureShareCoreEnums.h"

/**
 * Type of serialized data in memory area
 */
enum class ETextureShareCoreInterprocessObjectDataType : uint8
{
	// Mem block not defined
	Undefined = 0,

	// data blocks by types
	Frame,
	FrameProxy
};

/**
 * Object synchronization state (internal use only)
 */
enum class ETextureShareCoreInterprocessObjectFrameSyncState: uint8
{
	Undefined = 0,
	FrameSyncLost,

	NewFrame,
	FrameConnected,
	FrameBegin,
	FrameEnd,

	FrameProxyBegin,
	FrameProxyEnd,
};

/**
 * Object barrier synchronization state (internal use only)
 */
enum class ETextureShareInterprocessObjectSyncBarrierState : uint8
{
	Undefined = 0,

	// this process does not use this barrier
	UnusedSyncStep,

	// Special logic for connection, because at this monent processes reconnected
	WaitConnection,
	AcceptConnection,

	Wait,
	Accept,

	ObjectLost,
	FrameSyncLost,

	InvalidLogic,
};
