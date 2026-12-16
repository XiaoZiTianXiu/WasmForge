// Copyright Epic Games, Inc. All Rights Reserved.

#include "IWasmBrowserMediaModule.h"
#include "WasmBrowserMediaPlayer.h"
#include "Modules/ModuleManager.h"

class FWasmBrowserMediaModule final : public IWasmBrowserMediaModule
{
public:
	virtual TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> CreatePlayer(IMediaEventSink& EventSink) override
	{
		return MakeShared<FWasmBrowserMediaPlayer, ESPMode::ThreadSafe>(EventSink);
	}
};

IMPLEMENT_MODULE(FWasmBrowserMediaModule, WasmBrowserMedia)
