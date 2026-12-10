// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkFaceSourceModule.h"
#include "Misc/CoreDelegates.h"

IMPLEMENT_MODULE(FLiveLinkFaceSourceModule, LiveLinkFaceSource);

void FLiveLinkFaceSourceModule::ShutdownModule()
{
	IModuleInterface::ShutdownModule();
}

void FLiveLinkFaceSourceModule::StartupModule()
{
	IModuleInterface::StartupModule();
}
