// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MJPEGDecoderElectraModule.h"
#include "MJPEGDecoder/ElectraMediaMJPEGDecoder.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "MJPEGDecoderElectraModule"

DEFINE_LOG_CATEGORY(LogMJPEGElectraDecoder);

class FMJPEGElectraDecoderModule : public IModuleInterface
{
public:
	void StartupModule() override
	{
		FElectraMediaMJPEGDecoder::Startup();
	}

	void ShutdownModule() override
	{
		FElectraMediaMJPEGDecoder::Shutdown();
	}

	bool SupportsDynamicReloading() override
	{
		// Codec could still be in use
		return false;
	}
};

IMPLEMENT_MODULE(FMJPEGElectraDecoderModule, MJPEGDecoderElectra);

#undef LOCTEXT_NAMESPACE
