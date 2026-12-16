// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class IMediaEventSink;
class IMediaPlayer;

/**
 * Module interface for the WasmForge browser HTML5 <video> media player backend.
 */
class IWasmBrowserMediaModule : public IModuleInterface
{
public:
	/**
	 * Creates a browser-backed media player instance.
	 */
	virtual TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> CreatePlayer(IMediaEventSink& EventSink) = 0;
};
