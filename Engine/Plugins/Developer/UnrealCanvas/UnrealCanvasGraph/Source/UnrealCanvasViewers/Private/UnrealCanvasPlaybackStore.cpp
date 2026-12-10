// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPlaybackStore.h"

FUnrealCanvasPlaybackStore& FUnrealCanvasPlaybackStore::Get()
{
	// Function-local static rather than a module member: this is read from widget constructors, and a
	// widget can be built before or after any given module's StartupModule depending on what pulled it
	// in first. Same reason FUnrealCanvasLiveMediaBudget does it.
	static FUnrealCanvasPlaybackStore Instance;
	return Instance;
}

TOptional<FUnrealCanvasPlaybackMark> FUnrealCanvasPlaybackStore::Find(const FString& Key) const
{
	if (Key.IsEmpty())
	{
		return {};
	}

	if (const FUnrealCanvasPlaybackMark* Found = Marks.Find(Key))
	{
		return *Found;
	}

	return {};
}

void FUnrealCanvasPlaybackStore::Record(const FString& Key, const FUnrealCanvasPlaybackMark& Mark)
{
	if (Key.IsEmpty())
	{
		return;
	}

	Marks.Add(Key, Mark);
}
