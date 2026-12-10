// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ImageUtils.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "IOS/IOSInputInterface.h"
#include "Modules/ModuleManager.h"
#include "Engine/Texture2D.h"

class FIOSGamepadUtils
{
public:

    struct GamepadGlyph
    {
        ControllerType ControllerType;
        FGamepadKeyNames::Type ButtonName;
        UTexture2D* ButtonTexture;
    };
	FIOSGamepadUtils();
	virtual ~FIOSGamepadUtils();

    UTexture2D* GetGamepadButtonGlyph(const FGamepadKeyNames::Type& ButtonKey, uint32 ControllerIndex);
    
private:
    TArray<GamepadGlyph> GlyphsArray;
};
