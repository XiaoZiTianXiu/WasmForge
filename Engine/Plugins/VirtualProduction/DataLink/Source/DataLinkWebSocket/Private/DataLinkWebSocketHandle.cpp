// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkWebSocketHandle.h"

namespace UE::DataLink
{

FWebSocketHandle FWebSocketHandle::GenerateNewHandle()
{
	static uint32 NextId = 0;

	FWebSocketHandle Handle;

	// Start from 1
	Handle.Id = ++NextId;

	// Handle edge case where NextId wraps around to 0.
	// 0 is reserved for invalid handles.
	if (Handle.Id == 0)
	{
		Handle.Id = ++NextId;
	}

	return Handle;
}

} // UE::DataLink
