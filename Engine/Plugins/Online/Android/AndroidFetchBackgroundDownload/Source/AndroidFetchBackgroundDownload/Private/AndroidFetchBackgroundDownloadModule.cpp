// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AndroidFetchBackgroundDownloadModule.h"


void FAndroidFetchBackgroundDownloadModule::StartupModule()
{
	FeatureWrapper = MakeShared<FAndroidPlatformBackgroundHttpModularFeatureWrapper>();
	FeatureWrapper->RegisterAsModularFeature();
}

void FAndroidFetchBackgroundDownloadModule::ShutdownModule()
{
	if (FeatureWrapper.IsValid())
	{
		FeatureWrapper->UnregisterAsModularFeature();
	}

	FeatureWrapper.Reset();
}

IMPLEMENT_MODULE(FAndroidFetchBackgroundDownloadModule, AndroidFetchBackgroundDownload);