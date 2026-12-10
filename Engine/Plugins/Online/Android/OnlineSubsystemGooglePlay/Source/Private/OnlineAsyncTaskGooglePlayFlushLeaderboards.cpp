// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OnlineAsyncTaskGooglePlayFlushLeaderboards.h"
#include "GooglePlayGamesWrapper.h"
#include "OnlineLeaderboardInterfaceGooglePlay.h"
#include "OnlineSubsystemGooglePlay.h"

FOnlineAsyncTaskGooglePlayFlushLeaderboards::FOnlineAsyncTaskGooglePlayFlushLeaderboards(
	FOnlineSubsystemGooglePlay* InSubsystem,
	FName InSessionName,
	TArray<FGooglePlayLeaderboardScore>&& InLeaderboardScores)
	: FOnlineAsyncTaskBasic(InSubsystem)
	, SessionName(InSessionName)
	, LeaderboardScores(MoveTemp(InLeaderboardScores))
{
}

void FOnlineAsyncTaskGooglePlayFlushLeaderboards::Tick()
{
	if ( !bStarted)
	{
		bStarted = true;
		bWasSuccessful = Subsystem->GetGooglePlayGamesWrapper().FlushLeaderboardsScores(this, MoveTemp(LeaderboardScores)); 
		bIsComplete = !bWasSuccessful;
	}
}

void FOnlineAsyncTaskGooglePlayFlushLeaderboards::TriggerDelegates()
{
	Subsystem->GetLeaderboardsGooglePlay()->TriggerOnLeaderboardFlushCompleteDelegates(SessionName, bWasSuccessful);
}

