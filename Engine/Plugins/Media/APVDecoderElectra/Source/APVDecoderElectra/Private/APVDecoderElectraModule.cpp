// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "APVDecoderElectraModule.h"
#include "APVDecoder/ElectraMediaAPVDecoder.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "APVDecoderElectraModule"

DEFINE_LOG_CATEGORY(LogAPVElectraDecoder);

class FAPVElectraDecoderModule : public IModuleInterface
{
public:
	void StartupModule() override
	{
		FElectraMediaAPVDecoder::Startup();
	}

	void ShutdownModule() override
	{
		FElectraMediaAPVDecoder::Shutdown();
	}

	bool SupportsDynamicReloading() override
	{
		// Codec could still be in use
		return false;
	}
};

IMPLEMENT_MODULE(FAPVElectraDecoderModule, APVDecoderElectra);

#undef LOCTEXT_NAMESPACE
