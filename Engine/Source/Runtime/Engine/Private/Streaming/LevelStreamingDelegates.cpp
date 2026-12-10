// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Streaming/LevelStreamingDelegates.h"

TMulticastDelegate<void(
	UWorld*, 
	const ULevelStreaming*, 
	ULevel* LevelIfLoaded,
	ELevelStreamingState Current,
	ELevelStreamingTargetState PrevTarget, 
	ELevelStreamingTargetState NewTarget)> FLevelStreamingDelegates::OnLevelStreamingTargetStateChanged;

TMulticastDelegate<void(
	UWorld*, 
	const ULevelStreaming*,
	ULevel* LevelIfLoaded,
	ELevelStreamingState PreviousState,
	ELevelStreamingState NewState
	)> FLevelStreamingDelegates::OnLevelStreamingStateChanged;

TMulticastDelegate<void(UWorld*, const ULevelStreaming*, ULevel* LoadedLevel)> FLevelStreamingDelegates::OnLevelBeginMakingVisible;
TMulticastDelegate<void(UWorld*, const ULevelStreaming*, ULevel* LoadedLevel)> FLevelStreamingDelegates::OnLevelBeginMakingInvisible;

