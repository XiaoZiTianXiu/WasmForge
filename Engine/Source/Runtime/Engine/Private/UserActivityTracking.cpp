// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UserActivityTracking.h"
#include "Engine/EngineTypes.h"
#include "Misc/CoreDelegates.h"
#include "Stats/Stats.h"

FUserActivityTracking::FOnActivityChanged FUserActivityTracking::OnActivityChanged;

FUserActivity FUserActivityTracking::UserActivity;
EUserActivityContext FUserActivityTracking::ContextFilter = EUserActivityContext::Game;		// default to expecting (and firing delegates for) Game activities

void FUserActivityTracking::SetContextFilter(EUserActivityContext InContext)
{
	ContextFilter = InContext;
}

void FUserActivityTracking::SetActivity(const FUserActivity& InUserActivity)
{ 
	if (InUserActivity.Context == ContextFilter)
	{
		QUICK_SCOPE_CYCLE_COUNTER(STAT_FUserActivityTracking_SetActivity);
		UserActivity = InUserActivity;
		OnActivityChanged.Broadcast(UserActivity);
		FCoreDelegates::UserActivityStringChanged.Broadcast(UserActivity.ActionName);
	}
}
