// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreamingDelegates.h"

UPixelStreamingDelegates* UPixelStreamingDelegates::Singleton = nullptr;
bool UPixelStreamingDelegates::bIsExiting = false;

UPixelStreamingDelegates* UPixelStreamingDelegates::CreateInstance()
{
	if (Singleton == nullptr && !bIsExiting)
	{
		Singleton = NewObject<UPixelStreamingDelegates>();
		Singleton->AddToRoot();
		return Singleton;
	}
	return Singleton;
}
