// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Animation/RigVMFunction_GetWorldTime.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_GetWorldTime)

FRigVMFunction_GetWorldTime_Execute()
{
	FDateTime Now = FDateTime::Now();
	Year = (float)Now.GetYear();
	Month = (float)Now.GetMonth();
	Day = (float)Now.GetDay();
	WeekDay = (float)Now.GetDayOfWeek();
	Hours = (float)Now.GetHour();
	Minutes = (float)Now.GetMinute();
	Seconds = float(Now.GetSecond()) + float(Now.GetMillisecond()) * 0.001f;
	OverallSeconds = (float)FPlatformTime::Seconds();
}


