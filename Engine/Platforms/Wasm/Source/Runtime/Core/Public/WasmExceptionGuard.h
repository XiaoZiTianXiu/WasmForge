// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#if PLATFORM_WASM

/**
 * Invokes Callback(UserData) inside a Wasm C++ exception boundary when native WebAssembly
 * exception handling (-WasmExceptions) is enabled. Catches escaping C++ exceptions from
 * exception-enabled plugins/third-party libraries so background Web Workers and the main
 * engine loop log diagnostics cleanly instead of terminating with an uncaught
 * WebAssembly.Exception.
 *
 * When -WasmExceptions is disabled (default), invokes Callback(UserData) directly with zero overhead.
 */
CORE_API bool WasmForgeInvokeGuarded(const TCHAR* Context, void (*Callback)(void*), void* UserData);

template <typename CallableType>
FORCEINLINE bool WasmForgeRunGuarded(const TCHAR* Context, CallableType&& Callable)
{
	auto* Ptr = &Callable;
	return WasmForgeInvokeGuarded(
		Context,
		[](void* RawPtr)
		{
			(*static_cast<decltype(Ptr)>(RawPtr))();
		},
		Ptr);
}

#endif // PLATFORM_WASM
