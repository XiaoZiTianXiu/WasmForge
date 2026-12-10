// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAPDecoderElectraModule.h"
#include "HAPDecoder/ElectraMediaHAPDecoder.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "HAPDecoderElectraModule"

DEFINE_LOG_CATEGORY(LogHAPElectraDecoder);

class FHAPElectraDecoderModule : public IModuleInterface
{
public:
	void StartupModule() override
	{
		FElectraMediaHAPDecoder::Startup();
	}

	void ShutdownModule() override
	{
		FElectraMediaHAPDecoder::Shutdown();
	}

	bool SupportsDynamicReloading() override
	{
		// Codec could still be in use
		return false;
	}
};

IMPLEMENT_MODULE(FHAPElectraDecoderModule, HAPDecoderElectra);

#undef LOCTEXT_NAMESPACE
