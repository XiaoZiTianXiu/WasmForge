// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#import <UIKit/UIKit.h>
#import <UIKit/UIKeyConstants.h>

namespace IOS
{
	enum class EUnrealKeyCode : uint32;
	
	/** Translate UI Kit USB Hid keycodes into Unreal Keycodes */
	EUnrealKeyCode TranslateUSBHIDToUnrealKeycode(UIKeyboardHIDUsage HIDKeycode);
}

