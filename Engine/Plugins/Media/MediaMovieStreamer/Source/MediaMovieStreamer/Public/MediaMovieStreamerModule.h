// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class FMediaMovieStreamer;
class UMediaMovieAssets;

class FMediaMovieStreamerModule : public IModuleInterface
{
public:
	/**
	 * Call this to get the MovieAssets.
	 */
	static UMediaMovieAssets* GetMovieAssets();

	/**
	 * Call this to get the MovieStreamer.
	 */
	MEDIAMOVIESTREAMER_API static const TSharedPtr<FMediaMovieStreamer, ESPMode::ThreadSafe> GetMovieStreamer();

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	static bool bStartedModule;
};
