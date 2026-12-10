// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IRewindDebuggerView.h"
#include "IRewindDebuggerViewCreator.h"

namespace TraceServices
{
	class IRewindDebuggerViewCreator;
}

class FRewindDebuggerViewCreators
{
public:
	static void EnumerateCreators(TFunctionRef<void(const IRewindDebuggerViewCreator*)> Callback);
	static const IRewindDebuggerViewCreator* GetCreator(FName CreatorName);
};
