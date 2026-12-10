// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "TimeTrialStartUI.h"

void UTimeTrialStartUI::StartCountdown()
{
	// pass control to BP
	BP_StartCountdown();
}

void UTimeTrialStartUI::FinishCountdown()
{
	// broadcast the delegate
	OnCountdownFinished.Broadcast();
}
