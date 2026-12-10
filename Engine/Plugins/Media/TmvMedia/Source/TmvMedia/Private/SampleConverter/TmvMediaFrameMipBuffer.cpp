// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SampleConverter/TmvMediaFrameMipBuffer.h"

#include "SampleConverter/TmvMediaTileResidency.h"

bool FTmvMediaFrameMipBuffer::IsAllocatedVirtualized() const
{
	const FTmvMediaTileResidency* Res = GetResidency();
	return Res != nullptr && (Res->Capacity > 0 || Res->IsShared());
}
