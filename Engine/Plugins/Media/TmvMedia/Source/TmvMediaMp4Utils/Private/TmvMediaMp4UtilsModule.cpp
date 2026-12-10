// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaMp4UtilsLog.h"
#include "TmvMediaMp4MuxerFactory.h"
#include "TmvMediaMp4DemuxerFactory.h"
#include "ITmvMediaModule.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogTmvMediaMp4Utils);

/** Implementation of TmvMediaMp4Utils Module. */
class FTmvMediaMp4UtilsModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override
	{
		MuxerFactory = MakeShared<FTmvMediaMp4MuxerFactory>();
		ITmvMediaModule::GetOrLoad().RegisterMuxerFactory(MuxerFactory);

		ApvMp4MuxerFactory = MakeShared<FTmvMediaApvMp4MuxerFactory>();
		ITmvMediaModule::GetOrLoad().RegisterMuxerFactory(ApvMp4MuxerFactory);

		DemuxerFactory = MakeShared<FTmvMediaMp4DemuxerFactory>();
		ITmvMediaModule::GetOrLoad().RegisterDemuxerFactory(DemuxerFactory);
	}

	virtual void ShutdownModule() override
	{
		if (ITmvMediaModule* TmvMediaModule = ITmvMediaModule::Get())
		{
			TmvMediaModule->UnregisterMuxerFactory(MuxerFactory);
			TmvMediaModule->UnregisterMuxerFactory(ApvMp4MuxerFactory);
			TmvMediaModule->UnregisterDemuxerFactory(DemuxerFactory);
		}
		MuxerFactory.Reset();
		ApvMp4MuxerFactory.Reset();
		DemuxerFactory.Reset();
	}
	//~ End IModuleInterface

private:
	TSharedPtr<FTmvMediaMp4MuxerFactory, ESPMode::ThreadSafe> MuxerFactory;
	TSharedPtr<FTmvMediaApvMp4MuxerFactory, ESPMode::ThreadSafe> ApvMp4MuxerFactory;
	TSharedPtr<FTmvMediaMp4DemuxerFactory, ESPMode::ThreadSafe> DemuxerFactory;
};

IMPLEMENT_MODULE(FTmvMediaMp4UtilsModule, TmvMediaMp4Utils);
