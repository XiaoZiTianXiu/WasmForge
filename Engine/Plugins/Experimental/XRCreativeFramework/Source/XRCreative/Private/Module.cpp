// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module.h"
#include "XRCreativeLog.h"


#define LOCTEXT_NAMESPACE "FXRCreativeModule"


DEFINE_LOG_CATEGORY(LogXRCreative);


void FXRCreativeModule::StartupModule()
{
}


void FXRCreativeModule::ShutdownModule()
{
}


IMPLEMENT_MODULE(FXRCreativeModule, XRCreative)


#undef LOCTEXT_NAMESPACE
