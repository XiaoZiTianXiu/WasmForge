// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasClientModule.h"

#include "UnrealCanvasImageDecode.h"

DEFINE_LOG_CATEGORY(LogUnrealCanvasClient);

#define LOCTEXT_NAMESPACE "FUnrealCanvasClientModule"

void FUnrealCanvasClientModule::StartupModule()
{
	// Node bodies decode their thumbnails on background threads, and module loading is
	// game-thread-only. Doing it here means the first one does not have to.
	UnrealCanvasImageDecode::PrepareForThreadedUse();
}

void FUnrealCanvasClientModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUnrealCanvasClientModule, UnrealCanvasClient)
