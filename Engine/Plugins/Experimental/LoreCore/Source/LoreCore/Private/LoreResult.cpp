// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreResult.h"

bool FLoreResult::IsSuccess() const
{
	// A zero status is only half of it. COMPLETE can report success and the stream still be cut
	// short so the check has to live here to hold in every configuration.
	return StatusCode == 0 && bEndEventDelivered;
}
