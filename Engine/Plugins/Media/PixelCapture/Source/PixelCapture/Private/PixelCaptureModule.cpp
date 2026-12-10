// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Logging/LogMacros.h"
#include "PixelCapturePrivate.h"

DEFINE_LOG_CATEGORY(LogPixelCapture);

class FPixelCaptureModule : public IModuleInterface
{
};

IMPLEMENT_MODULE(FPixelCaptureModule, PixelCapture)
