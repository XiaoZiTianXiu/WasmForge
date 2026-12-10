// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MultiPlatformTargetReceiptBuildWorkers.h"

#include "Containers/StringView.h"
#include "Containers/UnrealString.h"

FMultiPlatformTargetReceiptBuildWorkers::FMultiPlatformTargetReceiptBuildWorkers(FStringView TargetReceiptFilePath)
{
	FString PathString(TargetReceiptFilePath);
	if (PathString.Contains(TEXT("$(Platform)")))
	{
		bAllPlatformsInitialized = true;
		PlatformSpecificWorkerFactories[SupportedPlatform_Win64].EmplaceUnchecked(PathString.Replace(TEXT("$(Platform)"), TEXT("Win64")));
		PlatformSpecificWorkerFactories[SupportedPlatform_Mac].EmplaceUnchecked(PathString.Replace(TEXT("$(Platform)"), TEXT("Mac")));
		PlatformSpecificWorkerFactories[SupportedPlatform_Linux].EmplaceUnchecked(PathString.Replace(TEXT("$(Platform)"), TEXT("Linux")));
	}
	else
	{
		PlatformSpecificWorkerFactories[0].EmplaceUnchecked(PathString);
	}
}

FMultiPlatformTargetReceiptBuildWorkers::~FMultiPlatformTargetReceiptBuildWorkers()
{
	if (bAllPlatformsInitialized)
	{
		PlatformSpecificWorkerFactories[SupportedPlatform_Win64].DestroyUnchecked();
		PlatformSpecificWorkerFactories[SupportedPlatform_Mac].DestroyUnchecked();
		PlatformSpecificWorkerFactories[SupportedPlatform_Linux].DestroyUnchecked();
	}
	else
	{
		PlatformSpecificWorkerFactories[0].DestroyUnchecked();
	}
}
