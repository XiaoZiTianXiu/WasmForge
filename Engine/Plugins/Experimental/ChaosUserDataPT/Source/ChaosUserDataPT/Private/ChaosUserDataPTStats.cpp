// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosUserDataPTStats.h"
#include "Stats/Stats.h"

namespace Chaos
{
	DEFINE_STAT(STAT_UserDataPT_SetData_GT);
	DEFINE_STAT(STAT_UserDataPT_RemoveData_GT);
	DEFINE_STAT(STAT_UserDataPT_GetData_PT);
	DEFINE_STAT(STAT_UserDataPT_GetData_GT);
	DEFINE_STAT(STAT_UserDataPT_UpdateData_PT);
	DEFINE_STAT(STAT_UserDataPT_RemoveData_PT);
	DEFINE_STAT(STAT_UserDataPT_ClearData_PT);
}
