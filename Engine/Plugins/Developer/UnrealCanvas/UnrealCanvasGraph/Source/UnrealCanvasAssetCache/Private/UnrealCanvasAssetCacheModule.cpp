// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Nothing to do at startup, on purpose.
//
// The cache is a UEditorSubsystem, so the engine constructs it on first
// `GetEditorSubsystem` and tears it down with the editor; the <ConversionCacheMountRoot>
// mount is established from the first artifact path it is asked about, because
// the disk backing lives beside the Unreal Canvas project's blobs rather than under
// this editor's Saved/ and is therefore not knowable at module load. And the
// conversion kinds seed themselves on first use inside the subsystem. A
// StartupModule that did any of those things would be doing them too early.

#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, UnrealCanvasAssetCache);
