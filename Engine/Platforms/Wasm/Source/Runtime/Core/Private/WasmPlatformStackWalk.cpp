// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Call stacks on Wasm come from JavaScript's Error().stack through emscripten_get_callstack. The wasm frames name
// functions only when the binary keeps a name section (Development); Shipping maps them offline with the .symbols file.

#include "WasmPlatformStackWalk.h"
#include "CoreTypes.h"
#include <emscripten/emscripten.h>
#include <string.h>

void FWasmPlatformStackWalk::StackWalkAndDump(ANSICHAR* HumanReadableString, SIZE_T HumanReadableStringSize, int32 IgnoreCount, void* Context)
{
	if (HumanReadableString == nullptr || HumanReadableStringSize == 0)
	{
		return;
	}
	HumanReadableString[0] = 0;
	const int Flags = EM_LOG_JS_STACK | EM_LOG_NO_PATHS; // the wasm frames appear in the JS stack with their names
	const int Needed = emscripten_get_callstack(Flags, nullptr, 0);
	if (Needed <= 0)
	{
		return;
	}
	emscripten_get_callstack(Flags, HumanReadableString, static_cast<int>(HumanReadableStringSize > 0x7fffffff ? 0x7fffffff : HumanReadableStringSize));
	HumanReadableString[HumanReadableStringSize - 1] = 0;
}

void FWasmPlatformStackWalk::StackWalkAndDump(ANSICHAR* HumanReadableString, SIZE_T HumanReadableStringSize, void* ProgramCounter, void* Context)
{
	StackWalkAndDump(HumanReadableString, HumanReadableStringSize, 0, Context);
}
