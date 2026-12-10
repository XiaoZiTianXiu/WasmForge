// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Key codes are the DOM's KeyboardEvent.keyCode values, which equal Windows' virtual
// key codes for every key the game binds; wasm-input.js resolves the left and right modifiers from KeyboardEvent.code to
// Windows' VK_LSHIFT..VK_RMENU values.

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformInput.h"

class FString;

struct FWasmPlatformInput : FGenericPlatformInput
{
	static INPUTCORE_API uint32 GetKeyMap(uint32* KeyCodes, FString* KeyNames, uint32 MaxMappings);
	static INPUTCORE_API uint32 GetCharKeyMap(uint32* KeyCodes, FString* KeyNames, uint32 MaxMappings);
};

typedef FWasmPlatformInput FPlatformInput;
