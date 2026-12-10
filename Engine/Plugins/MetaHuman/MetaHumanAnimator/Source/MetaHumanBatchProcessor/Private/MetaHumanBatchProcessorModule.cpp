// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanBatchProcessorModule.h"
#include "MetaHumanBatchMenuExtensions.h"

void FMetaHumanBatchProcessorModule::StartupModule()
{
	// Register our menu extensions
	MetaHumanBatchMenuExtensions = MakeUnique<FMetaHumanBatchMenuExtensions>();
	MetaHumanBatchMenuExtensions->RegisterMenuExtensions();
}

void FMetaHumanBatchProcessorModule::ShutdownModule()
{
	MetaHumanBatchMenuExtensions->UnregisterMenuExtensions();
}

IMPLEMENT_MODULE(FMetaHumanBatchProcessorModule, MetaHumanBatchProcessor)
