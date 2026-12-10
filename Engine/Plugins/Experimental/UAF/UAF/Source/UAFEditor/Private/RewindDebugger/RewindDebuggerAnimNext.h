// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RewindDebugger/UAFTrace.h"

#if UAF_TRACE_ENABLED
#include "CoreMinimal.h"
#include "IRewindDebugger.h"
#include "IRewindDebuggerExtension.h"

// Rewind debugger extension for Chooser support

class FRewindDebuggerUAF : public IRewindDebuggerExtension
{
public:
	FRewindDebuggerUAF();
	virtual ~FRewindDebuggerUAF() {};

	virtual void Update(float DeltaTime, IRewindDebugger* RewindDebugger) override;
};
#endif //UAF_TRACE_ENABLED
