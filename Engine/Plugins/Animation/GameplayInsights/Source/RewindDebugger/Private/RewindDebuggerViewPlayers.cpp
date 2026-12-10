// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerViewPlayers.h"

#define LOCTEXT_NAMESPACE "RewindDebuggerViewPlayers"

namespace UE::RewindDebuggerViewPlayers::Private
{
	struct FPlayerColor
	{
		FColor Color;
		FText Name;
	};

	const TArray<FPlayerColor>& GetPlayerColors()
	{
		static const TArray<FPlayerColor> PlayerColors =
		{
			{ FColor::Cyan, LOCTEXT("ColorCyan", "Cyan") },
			{ FColor::Orange, LOCTEXT("ColorOrange", "Orange") },
			{ FColor::Magenta, LOCTEXT("ColorMagenta", "Magenta") },
			{ FColor::Yellow, LOCTEXT("ColorYellow", "Yellow") },
			{ FColor::Green, LOCTEXT("ColorGreen", "Green") },
			{ FColor::Red, LOCTEXT("ColorRed", "Red") },
		};
		return PlayerColors;
	}
}

void FRewindDebuggerViewPlayers::Update(const IGameplayProvider::ViewTimeline& Timeline)
{
	const uint64 NumEvents = Timeline.GetEventCount();
	if (NumEvents < NumEventsScanned)
	{
		Reset();
	}

	for (; NumEventsScanned < NumEvents; ++NumEventsScanned)
	{
		PlayerIds.AddUnique(Timeline.GetEvent(NumEventsScanned).PlayerId);
	}
}

void FRewindDebuggerViewPlayers::Reset()
{
	PlayerIds.Reset();
	NumEventsScanned = 0;
}

FColor FRewindDebuggerViewPlayers::GetPlayerColor(const int32 PlayerIndex)
{
	const TArray<UE::RewindDebuggerViewPlayers::Private::FPlayerColor>& PlayerColors = UE::RewindDebuggerViewPlayers::Private::GetPlayerColors();
	return PlayerColors[PlayerIndex % PlayerColors.Num()].Color;
}

FText FRewindDebuggerViewPlayers::GetPlayerColorName(const int32 PlayerIndex)
{
	const TArray<UE::RewindDebuggerViewPlayers::Private::FPlayerColor>& PlayerColors = UE::RewindDebuggerViewPlayers::Private::GetPlayerColors();
	return PlayerColors[PlayerIndex % PlayerColors.Num()].Name;
}

#undef LOCTEXT_NAMESPACE
