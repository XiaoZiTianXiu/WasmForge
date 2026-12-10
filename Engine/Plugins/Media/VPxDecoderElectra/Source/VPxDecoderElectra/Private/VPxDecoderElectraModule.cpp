// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VPxDecoderElectraModule.h"
#include "VPxDecoder/ElectraMediaVPxDecoder.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "VPxDecoderElectraModule"

DEFINE_LOG_CATEGORY(LogVPxElectraDecoder);

class FVPxElectraDecoderModule : public IModuleInterface
{
public:
	void StartupModule() override
	{
		FElectraMediaVPxDecoder::Startup();
	}

	void ShutdownModule() override
	{
		FElectraMediaVPxDecoder::Shutdown();
	}

	bool SupportsDynamicReloading() override
	{
		// Codec could still be in use
		return false;
	}
};

IMPLEMENT_MODULE(FVPxElectraDecoderModule, VPxDecoderElectra);

#undef LOCTEXT_NAMESPACE
