// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"

struct FNavLogRecord;

namespace NavLogSymbolication
{
	// Resolve R.CallstackAddrs (raw return addresses) into R.Callstack (function names).
	// No-op if there are no addresses or Callstack is already populated. Leading frames
	// that belong to the recorder/capture machinery are trimmed for readable output.
	void SymbolicateInPlace(FNavLogRecord& R);
}
