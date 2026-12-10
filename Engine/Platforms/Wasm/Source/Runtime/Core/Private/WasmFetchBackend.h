// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include <emscripten/wasmfs.h>

namespace UE::WasmFetchBackend
{
	/**
	 * A read-only WasmFS backend of files fetched below BaseUrl (a file at the backend's root reads BaseUrl itself), read on the
	 * page's IO worker. WasmFS's fetch backend does the same from a pthread of its own; null if the IO worker did not start
	 */
	backend_t Create(const char* BaseUrl, uint32 ChunkSize);
}
