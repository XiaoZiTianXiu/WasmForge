// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/MutableRuntimeModule.h"

#include "Modules/ModuleManager.h"
#include "MuR/Platform.h"
#include "MuR/BlockCompression/Miro/Miro.h"

IMPLEMENT_MODULE(FMutableRuntimeModule, MutableRuntime);

DEFINE_LOG_CATEGORY(LogMutableCore);

namespace
{
	static int32 SInitialized = 0;
	static int32 SFinalized = 0;
}


void FMutableRuntimeModule::StartupModule()
{
	if (!SInitialized)
	{
		SInitialized = 1;
		SFinalized = 0;

		miro::initialize();
	}
}


void FMutableRuntimeModule::ShutdownModule()
{
	if (SInitialized && !SFinalized)
	{
		miro::finalize();

		SFinalized = 1;
		SInitialized = 0;
	}
}

