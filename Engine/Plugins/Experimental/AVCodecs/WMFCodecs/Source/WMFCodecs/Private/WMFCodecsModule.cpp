// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma comment(lib, "mfplat")
#pragma comment(lib, "mfuuid")
#pragma comment(lib, "mfreadwrite")

#include "Modules/ModuleManager.h"

#include "Audio/Encoders/AudioEncoderWMF.h"
#include "Audio/Encoders/Configs/AudioEncoderConfigAAC.h"
#include "Audio/Resources/AudioResourceCPU.h"

class FWMFCodecModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
#if PLATFORM_WINDOWS
			FAudioEncoder::RegisterPermutationsOf<FAudioEncoderWMF>
				::With<FAudioResourceCPU>
				::And<FAudioEncoderConfigWMF, FAudioEncoderConfigAAC>();
#endif
	}
};

IMPLEMENT_MODULE(FWMFCodecModule, WMFCodecs);
