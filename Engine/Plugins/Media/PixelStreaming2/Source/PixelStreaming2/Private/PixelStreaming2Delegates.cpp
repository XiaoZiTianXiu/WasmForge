// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreaming2Delegates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PixelStreaming2Delegates)

UPixelStreaming2Delegates* UPixelStreaming2Delegates::Singleton = nullptr;

UPixelStreaming2Delegates* UPixelStreaming2Delegates::Get()
{
	if (Singleton == nullptr && !IsEngineExitRequested())
	{
		Singleton = NewObject<UPixelStreaming2Delegates>();
		Singleton->AddToRoot();
	}
	return Singleton;
}

UPixelStreaming2Delegates::~UPixelStreaming2Delegates()
{
	Singleton = nullptr;
}
