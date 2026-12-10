// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VirtualTexturing.h"
#include "VirtualTextureEnum.h"

DEFINE_LOG_CATEGORY(LogVirtualTexturing);


// ----------------------------------------------------------------------------------

FVTProducerDescription::FVTProducerDescription()
	: Priority(EVTProducerPriority::Normal) // Cannot inline-initialize because EVTProducerPriority is forward-declared
{}


// ----------------------------------------------------------------------------------

void FVirtualTextureLocalTileRequest::ValidatePriorities() const
{
	static_assert(static_cast<uint64>(EVTProducerPriority::Count) <= (1 << 3), "EVTProducerPriority should be packable on 3 bits");
	static_assert(static_cast<uint64>(EVTInvalidatePriority::Count) <= (1 << 1), "EVTInvalidatePriority should be packable on 1 bit");
	checkSlow(ProducerPriority < (1 << 3));
	checkSlow(InvalidatePriority < (1 << 1));
}
