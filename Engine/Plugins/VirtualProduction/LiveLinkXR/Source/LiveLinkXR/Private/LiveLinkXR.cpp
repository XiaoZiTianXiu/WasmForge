// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkXR.h"

#define LOCTEXT_NAMESPACE "LiveLinkXRModule"

DEFINE_LOG_CATEGORY(LogLiveLinkXR);

void FLiveLinkXRModule::StartupModule()
{
}

void FLiveLinkXRModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FLiveLinkXRModule, LiveLinkXR)