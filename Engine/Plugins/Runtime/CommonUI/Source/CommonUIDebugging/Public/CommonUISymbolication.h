// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"

#define UE_API COMMONUIDEBUGGING_API

struct FCommonUIEvent;

namespace CommonUISymbolication
{
	// Resolve E.CallstackAddrs (raw return addresses) into E.Callstack (function names).
	// No-op if there are no addresses or Callstack is already populated. Leading frames
	// that belong to the event logger/capture machinery are trimmed for readable output.
	UE_API void SymbolicateInPlace(FCommonUIEvent& E);
}

#undef UE_API
