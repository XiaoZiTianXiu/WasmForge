// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HitchProtectionModel.h"

#include "Engine/Engine.h"

namespace UE::TakeRecorder
{
bool HitchProtectionModel::CanInitializeHitchProtection()
{
	if (!GEngine)
	{
		return false;
	}

	UEngineCustomTimeStep* CustomTimeStep = GEngine->GetCustomTimeStep();
	
	// If a custom time step is set, we cannot run hitch protection because it requires overriding the timestep.
	// We don't want to interrupt a synchronized genlock when the user starts recording.
	return CustomTimeStep == nullptr;
}

FText HitchProtectionModel::GetHitchProtectionDisabledReasonText()
{
	return NSLOCTEXT("TakeRecorder", "HitchProtection.CannotInitializeReason", "To use hitch protection, clear the custom engine timestep first.");
}
}
