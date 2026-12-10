// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ITmvMediaModule.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "TmvMediaWmfLog.h"
#include "TmvMediaWmfMp4Muxer.h"

DEFINE_LOG_CATEGORY(LogTmvMediaWmf);

/** Registers the Media Foundation muxers with the TMV transcoder. */
class FTmvMediaWmfModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override
	{
		Mp4MuxerFactory = MakeShared<UE::TmvMedia::Wmf::FTmvMediaWmfMp4MuxerFactory, ESPMode::ThreadSafe>();
		ITmvMediaModule::GetOrLoad().RegisterMuxerFactory(Mp4MuxerFactory);
	}

	virtual void ShutdownModule() override
	{
		if (ITmvMediaModule* TmvMediaModule = ITmvMediaModule::Get())
		{
			TmvMediaModule->UnregisterMuxerFactory(Mp4MuxerFactory);
		}
		Mp4MuxerFactory.Reset();
	}
	//~ End IModuleInterface

private:
	TSharedPtr<UE::TmvMedia::Wmf::FTmvMediaWmfMp4MuxerFactory, ESPMode::ThreadSafe> Mp4MuxerFactory;
};

IMPLEMENT_MODULE(FTmvMediaWmfModule, TmvMediaWmf);
