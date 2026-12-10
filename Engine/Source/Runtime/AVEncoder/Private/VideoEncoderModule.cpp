// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VideoEncoderCommon.h"
#include "Modules/ModuleManager.h"

#include "VideoEncoderFactory.h"

class FAVEncoderModule : public IModuleInterface
{
public:

	void ShutdownModule()
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		AVEncoder::FVideoEncoderFactory::Shutdown();
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
};

IMPLEMENT_MODULE(FAVEncoderModule, AVEncoder);
