// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

struct FGooglePlayLeaderboardScore
{
	// Leaderboard ID as shown in GooglePlay Console
	FString GooglePlayLeaderboardId;
	// Leaderboard score
	int64 Score = 0;
};
