// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkOpenTrackIO.h"

#define LOCTEXT_NAMESPACE "LiveLinkOpenTrackIOModule"

DEFINE_LOG_CATEGORY(LogLiveLinkOpenTrackIO);

void FLiveLinkOpenTrackIOModule::StartupModule()
{
}

void FLiveLinkOpenTrackIOModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FLiveLinkOpenTrackIOModule, LiveLinkOpenTrackIO)