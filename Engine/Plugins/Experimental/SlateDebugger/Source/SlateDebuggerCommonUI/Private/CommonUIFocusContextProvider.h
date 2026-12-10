// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "SlateDebuggerFocusContextProvider.h"

/** Adds the CommonUI action router's state (input mode, active root, action domain, leafmost activatable widget) to focus records. */
class FCommonUIFocusContextProvider : public ISlateDebuggerFocusContextProvider
{
public:
	virtual void GatherFocusContext(int32 UserIndex, TArray<FNavLogContextEntry>& OutContext) const override;
};
