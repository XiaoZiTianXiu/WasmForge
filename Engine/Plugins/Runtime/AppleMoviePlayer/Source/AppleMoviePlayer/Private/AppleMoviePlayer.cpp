// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AppleMoviePlayer.h"
#include "Modules/ModuleInterface.h"
#include "MoviePlayer.h"
#include "AppleMovieStreamer.h"

#include "Misc/CoreDelegates.h"

TSharedPtr<FAVPlayerMovieStreamer, ESPMode::ThreadSafe> AppleMovieStreamer;

class FAppleMoviePlayerModule : public IModuleInterface
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override
	{
		FAVPlayerMovieStreamer *Streamer = new FAVPlayerMovieStreamer;
		AppleMovieStreamer = MakeShareable(Streamer);

        FCoreDelegates::RegisterMovieStreamerDelegate.Broadcast(AppleMovieStreamer);
	}

	virtual void ShutdownModule() override
	{
        if (AppleMovieStreamer.IsValid())
        {
            FCoreDelegates::UnRegisterMovieStreamerDelegate.Broadcast(AppleMovieStreamer);
            AppleMovieStreamer.Reset();
        }
	}
};

IMPLEMENT_MODULE( FAppleMoviePlayerModule, AppleMoviePlayer )
