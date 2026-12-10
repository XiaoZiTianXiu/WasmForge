// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FText;

/**
 * This is a stateless model for hitch protection. 
 */
namespace UE::TakeRecorder::HitchProtectionModel
{
/** @return Whether hitch protection can be initialized. False if there is an incompatible engine timestep set. */
bool CanInitializeHitchProtection(); 

/** @return Returns why hitch protection cannot be initialized */
FText GetHitchProtectionDisabledReasonText();
}
