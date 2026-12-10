// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The key map of InputCore/Private/Windows/WindowsPlatformInput.cpp with the DOM's
// key codes written out (they equal Windows' virtual key codes; the browser has no MapVirtualKey, so the OEM keys use the
// US layout's characters).

#include "WasmPlatformInput.h"
#include "Containers/UnrealString.h"

uint32 FWasmPlatformInput::GetKeyMap(uint32* KeyCodes, FString* KeyNames, uint32 MaxMappings)
{
#define ADDKEYMAP(KeyCode, KeyName) if (NumMappings < MaxMappings) { KeyCodes[NumMappings] = KeyCode; KeyNames[NumMappings] = KeyName; ++NumMappings; };

	uint32 NumMappings = 0;
	if (KeyCodes && KeyNames && (MaxMappings > 0))
	{
		// Mouse buttons (wasm-input.js sends these codes for pointer buttons 0, 2, 1, 3, 4)
		ADDKEYMAP(0x01, TEXT("LeftMouseButton"));
		ADDKEYMAP(0x02, TEXT("RightMouseButton"));
		ADDKEYMAP(0x04, TEXT("MiddleMouseButton"));
		ADDKEYMAP(0x05, TEXT("ThumbMouseButton"));
		ADDKEYMAP(0x06, TEXT("ThumbMouseButton2"));

		ADDKEYMAP(8, TEXT("BackSpace"));
		ADDKEYMAP(9, TEXT("Tab"));
		ADDKEYMAP(13, TEXT("Enter"));
		ADDKEYMAP(19, TEXT("Pause"));
		ADDKEYMAP(20, TEXT("CapsLock"));
		ADDKEYMAP(27, TEXT("Escape"));
		ADDKEYMAP(32, TEXT("SpaceBar"));
		ADDKEYMAP(33, TEXT("PageUp"));
		ADDKEYMAP(34, TEXT("PageDown"));
		ADDKEYMAP(35, TEXT("End"));
		ADDKEYMAP(36, TEXT("Home"));
		ADDKEYMAP(37, TEXT("Left"));
		ADDKEYMAP(38, TEXT("Up"));
		ADDKEYMAP(39, TEXT("Right"));
		ADDKEYMAP(40, TEXT("Down"));
		ADDKEYMAP(45, TEXT("Insert"));
		ADDKEYMAP(46, TEXT("Delete"));

		// Letters and digits by key code, which equals Windows' virtual key (the uppercase letter, the digit) whatever the
		// Shift and layout state. The character code the Wasm application passes is the DOM's KeyboardEvent.key, the typed
		// character ('w', or '!' for Shift+1), and the char map has uppercase letters only: without these, every letter typed
		// without Shift mapped to no key, so the game saw Esc, Tab and the arrows but not WASD
		for (uint32 Index = 0; Index < 26; ++Index)
		{
			ADDKEYMAP('A' + Index, FString::Chr(TCHAR('A' + Index)));
		}
		static const TCHAR* Digits[] = { TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"), TEXT("Five"), TEXT("Six"),
			TEXT("Seven"), TEXT("Eight"), TEXT("Nine") };
		for (uint32 Index = 0; Index < 10; ++Index)
		{
			ADDKEYMAP('0' + Index, Digits[Index]);
		}

		static const TCHAR* NumPad[] = { TEXT("NumPadZero"), TEXT("NumPadOne"), TEXT("NumPadTwo"), TEXT("NumPadThree"), TEXT("NumPadFour"),
			TEXT("NumPadFive"), TEXT("NumPadSix"), TEXT("NumPadSeven"), TEXT("NumPadEight"), TEXT("NumPadNine") };
		for (uint32 Index = 0; Index < 10; ++Index)
		{
			ADDKEYMAP(96 + Index, NumPad[Index]);
		}
		ADDKEYMAP(106, TEXT("Multiply"));
		ADDKEYMAP(107, TEXT("Add"));
		ADDKEYMAP(109, TEXT("Subtract"));
		ADDKEYMAP(110, TEXT("Decimal"));
		ADDKEYMAP(111, TEXT("Divide"));

		for (uint32 Index = 0; Index < 12; ++Index)
		{
			ADDKEYMAP(112 + Index, *FString::Printf(TEXT("F%u"), Index + 1));
		}
		ADDKEYMAP(144, TEXT("NumLock"));
		ADDKEYMAP(145, TEXT("ScrollLock"));

		ADDKEYMAP(160, TEXT("LeftShift"));
		ADDKEYMAP(161, TEXT("RightShift"));
		ADDKEYMAP(162, TEXT("LeftControl"));
		ADDKEYMAP(163, TEXT("RightControl"));
		ADDKEYMAP(164, TEXT("LeftAlt"));
		ADDKEYMAP(165, TEXT("RightAlt"));
		ADDKEYMAP(91, TEXT("LeftCommand"));
		ADDKEYMAP(92, TEXT("RightCommand"));

		// OEM keys (US layout) by the engine's key names, as FGenericPlatformInput::GetStandardPrintableKeyMap names their
		// characters: a character as the name ("`") made a new key that no binding uses, so ` never opened the console
		struct FOem { uint32 Code; const TCHAR* Name; };
		static const FOem Oem[] = { { 186, TEXT("Semicolon") }, { 187, TEXT("Equals") }, { 188, TEXT("Comma") }, { 189, TEXT("Hyphen") },
			{ 190, TEXT("Period") }, { 191, TEXT("Slash") }, { 192, TEXT("Tilde") }, { 219, TEXT("LeftBracket") },
			{ 220, TEXT("Backslash") }, { 221, TEXT("RightBracket") }, { 222, TEXT("Apostrophe") } };
		for (const FOem& Key : Oem)
		{
			ADDKEYMAP(Key.Code, Key.Name);
		}
	}

	check(NumMappings < MaxMappings);
	return NumMappings;

#undef ADDKEYMAP
}

uint32 FWasmPlatformInput::GetCharKeyMap(uint32* KeyCodes, FString* KeyNames, uint32 MaxMappings)
{
	return FGenericPlatformInput::GetStandardPrintableKeyMap(KeyCodes, KeyNames, MaxMappings, true, false);
}
