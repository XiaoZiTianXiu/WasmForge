// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "SimModule/VehicleBlackboard.h"


void FVehicleBlackboard::Invalidate(FName ObjName)
{
	ObjectsByName.Remove(ObjName);
}

void FVehicleBlackboard::Invalidate(EInvalidationReason Reason)
{
	switch (Reason)
	{
		default:
		case EInvalidationReason::FullReset:
			ObjectsByName.Empty();
			break;

		// TODO: Support other reasons
	}
}

