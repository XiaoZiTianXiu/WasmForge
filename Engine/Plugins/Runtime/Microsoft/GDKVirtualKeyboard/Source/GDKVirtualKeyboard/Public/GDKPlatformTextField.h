// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Application/IPlatformTextField.h"

#if WITH_GRDK
#include "GDKTaskQueueHelpers.h"

class FGDKPlatformTextField : public IPlatformTextField
{
public:
	FGDKPlatformTextField();
	~FGDKPlatformTextField();

	virtual void ShowVirtualKeyboard(bool bShow, int32 UserIndex, TSharedPtr<IVirtualKeyboardEntry> TextEntryWidget) override;

private:
	void VirtualKeyboardCallbackBackgroundThread(TWeakPtr<IVirtualKeyboardEntry> WeakTextEntryWidget, FString StringResult, ETextEntryType EntryType);
	void VirtualKeyboardCallbackGameThread(TWeakPtr<IVirtualKeyboardEntry> WeakTextEntryWidget, FString StringResult, ETextEntryType EntryType);

	void KillExisitingDialog();

	FCriticalSection AsyncBlockCrit;
	TUniquePtr<FGDKAsyncBlock> KeyboardAsyncBlock;
	double DebounceTime;
};

#endif //WITH_GRDK
