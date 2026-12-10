// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Templates/TypeHash.h"

namespace UE::DataLink
{

class FWebSocketHandle
{
public:
	static FWebSocketHandle GenerateNewHandle();

	void Reset()
	{
		Id = 0;
	}

	bool IsValid() const
	{
		return Id != 0;
	}

	bool operator==(const FWebSocketHandle& InOther) const
	{
		return Id == InOther.Id;
	}

	friend uint32 GetTypeHash(const FWebSocketHandle& InHandle)
	{
		return ::GetTypeHash(InHandle.Id);
	}

private:
	uint32 Id = 0;
};

} // UE::DataLink
