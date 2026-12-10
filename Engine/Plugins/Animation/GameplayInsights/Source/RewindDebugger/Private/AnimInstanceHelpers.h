// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IRewindDebuggerDoubleClickHandler.h"

class FAnimInstanceDoubleClickHandler : public IRewindDebuggerDoubleClickHandler
{
	virtual FName GetTargetTypeName() const override;
	bool HandleDoubleClick(IRewindDebugger* RewindDebugger) override;
};

class FAnimInstanceMenu
{
public:
	static void Register();
};