// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "HAL/Platform.h"

namespace UE::Net
{

// Quantized/POD state for FRemoteObjectReference
struct FQuantizedRemoteObjectReference
{
	uint64 ObjectId;
	uint16 ServerId;
	alignas(8) uint8 QuantizedPathNameStruct[32];

	bool IsValid() const
	{
		return ObjectId != 0 && ServerId != 0;
	}

	bool operator==(const FQuantizedRemoteObjectReference& Other) const
	{
		// Equal only if the object itself is the same
		return ObjectId == Other.ObjectId;
	}
};

}
