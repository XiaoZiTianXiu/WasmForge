// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AppleProResDecoderElectraModule.h"
#include "ProResDecoder/ElectraMediaProResDecoder.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "AppleProResDecoderElectraModule"

DEFINE_LOG_CATEGORY(LogProResElectraDecoder);

class FAppleProResElectraDecoderModule : public IModuleInterface
{
public:
	void StartupModule() override
	{
		FElectraMediaProResDecoder::Startup();
	}

	void ShutdownModule() override
	{
		FElectraMediaProResDecoder::Shutdown();
	}

	bool SupportsDynamicReloading() override
	{
		// Codec could still be in use
		return false;
	}
};

IMPLEMENT_MODULE(FAppleProResElectraDecoderModule, AppleProResDecoderElectra);

#undef LOCTEXT_NAMESPACE
