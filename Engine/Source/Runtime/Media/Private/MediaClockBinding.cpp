// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaClockBinding.h"

#include "CoreGlobals.h"
#include "Modules/ModuleManager.h"
#include "UObject/NameTypes.h"

#include "IMediaModule.h"
#include "MediaClock.h"


TSharedPtr<IMediaClock, ESPMode::ThreadSafe> UE::Media::GetGlobalClock()
{
	static const FName MediaModuleName("Media");

	// LoadModulePtr can only be used on the game thread; anything else (the async loading
	// thread, for instance) has to make do with the module already having been loaded.
	IMediaModule* MediaModule = IsInGameThread()
		? FModuleManager::LoadModulePtr<IMediaModule>(MediaModuleName)
		: FModuleManager::GetModulePtr<IMediaModule>(MediaModuleName);

	if (MediaModule == nullptr)
	{
		return nullptr;
	}

	// FMediaModule's clock is an FMediaClock, owned by a shared pointer.
	return static_cast<FMediaClock&>(MediaModule->GetClock()).AsShared();
}

TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> UE::Media::CreateClock()
{
	return MakeShared<FMediaClock, ESPMode::ThreadSafe>();
}
