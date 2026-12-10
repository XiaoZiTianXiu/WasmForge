// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Clang math without x86 intrinsics. (UE59: PLATFORM_ENABLE_VECTORINTRINSICS is not 0 on Wasm: it follows
// WASM_SSE_EMULATION, 1 by default, so UE's vector math uses SSE through Emscripten's headers; FPlatformMath stays Clang's.)

#pragma once

#include "CoreTypes.h"
#include "Clang/ClangPlatformMath.h"
#include "WasmSystemIncludes.h"

struct FWasmPlatformMath : public FClangPlatformMath
{
};

typedef FWasmPlatformMath FPlatformMath;
