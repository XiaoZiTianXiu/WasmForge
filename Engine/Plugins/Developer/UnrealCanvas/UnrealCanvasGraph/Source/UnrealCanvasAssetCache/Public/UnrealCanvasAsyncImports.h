// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class UAssetImportTask;

namespace UE::UnrealCanvasBridge::Import
{
	/**
	 * Tracks an async import that has not run yet, so the editor waits for it before it exits.
	 *
	 * Interchange finishes the imports still running in UEngine::PreExit, after the editor
	 * subsystems are gone, and AssetTools' completion callback then reaches the import subsystem
	 * through a null pointer. The editor's close button refuses to close while an import runs,
	 * but a quit requested from code does not ask. The caller keeps the task alive until its
	 * import has run.
	 */
	UNREALCANVASASSETCACHE_API void TrackAsyncImport(UAssetImportTask* Task);
}
