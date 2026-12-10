// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/BitArray.h"

class FNetConnectionIdHandler
{
public:
	ENGINE_API FNetConnectionIdHandler();
	ENGINE_API ~FNetConnectionIdHandler();

	ENGINE_API void Init(uint32 IdCount);

	ENGINE_API uint32 Allocate();
	ENGINE_API void Free(uint32 Id);

	ENGINE_API uint32 GetMaxConnectionIdCount() const;

private:
	TBitArray<> UsedIds;
	uint32 IdHint;
};
