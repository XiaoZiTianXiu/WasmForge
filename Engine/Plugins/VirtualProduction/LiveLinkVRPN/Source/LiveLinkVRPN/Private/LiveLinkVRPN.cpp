// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkVRPN.h"

#define LOCTEXT_NAMESPACE "LiveLinkVRPNModule"

DEFINE_LOG_CATEGORY(LogLiveLinkVRPN);

void FLiveLinkVRPNModule::StartupModule()
{
}

void FLiveLinkVRPNModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FLiveLinkVRPNModule, LiveLinkVRPN)