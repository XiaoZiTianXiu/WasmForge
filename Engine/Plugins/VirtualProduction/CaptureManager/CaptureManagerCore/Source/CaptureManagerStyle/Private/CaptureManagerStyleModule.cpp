// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerStyleModule.h"

#include "Styling/SlateStyleRegistry.h"
#include "CaptureManagerStyle.h"


IMPLEMENT_MODULE(FCaptureManagerStyleModule, CaptureManagerStyle)

void FCaptureManagerStyleModule::StartupModule()
{
	FSlateStyleRegistry::RegisterSlateStyle(FCaptureManagerStyle::Get());
	FCaptureManagerStyle::ReloadTextures();
}

void FCaptureManagerStyleModule::ShutdownModule()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(FCaptureManagerStyle::Get());
}
