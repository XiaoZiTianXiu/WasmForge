// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The browser's on-screen keyboard (UE-418578). A browser opens it only for a focused text field of the page, and the game is
// a canvas, so a text box that asks for the keyboard gets a page field: the field takes the browser's focus, the
// keyboard types into it, and each change of its text becomes the text box's text, as with Android's native keyboard.
// The field is hidden until the keyboard is up, then shown as a bar above it, since the keyboard can cover the text box.
// Slate asks only where FPlatformApplicationMisc::RequiresVirtualKeyboard says so (a phone or a tablet).

#pragma once

#include "CoreTypes.h"
#include "Framework/Application/IPlatformTextField.h"
#include "Templates/SharedPointer.h"

class IVirtualKeyboardEntry;

class FWasmPlatformTextField : public IPlatformTextField
{
public:
	virtual ~FWasmPlatformTextField() override;

	/** Game thread. Showing for a text box that already has the keyboard asks the browser for it again: the player may have
	 *  closed it (Android's back button), which the page is not told */
	virtual void ShowVirtualKeyboard(bool bShow, int32 UserIndex, TSharedPtr<IVirtualKeyboardEntry> TextEntryWidget) override;

	/** False while a page field has the keyboard: the field owns the caret, and a caret Slate moved on its own (a tap in the
	 *  text box) would not be where the typing goes */
	virtual bool AllowMoveCursor() override;

private:
	void Hide();

	bool bShown = false;
};

typedef FWasmPlatformTextField FPlatformTextField;
