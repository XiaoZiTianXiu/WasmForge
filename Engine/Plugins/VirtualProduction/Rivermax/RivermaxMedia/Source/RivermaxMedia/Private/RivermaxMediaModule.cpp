// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RivermaxMediaModule.h"

#include "Modules/ModuleManager.h"
#include "RivermaxMediaPlayer.h"



void FRivermaxMediaModule::StartupModule()
{
}

void FRivermaxMediaModule::ShutdownModule()
{

}

TSharedPtr<IMediaPlayer> FRivermaxMediaModule::CreatePlayer(IMediaEventSink& EventSink)
{
	return MakeShared<UE::RivermaxMedia::FRivermaxMediaPlayer>(EventSink);
}

IMPLEMENT_MODULE(FRivermaxMediaModule, RivermaxMedia);
