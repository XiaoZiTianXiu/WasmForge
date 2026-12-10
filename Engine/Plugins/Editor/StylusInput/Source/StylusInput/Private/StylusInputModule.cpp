// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <Modules/ModuleManager.h>

namespace UE::StylusInput::Private
{
	void RegisterModularFeature();
	void UnregisterModularFeature();

	class FStylusInputModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override
		{
			RegisterModularFeature();
		}

		virtual void ShutdownModule() override
		{
			UnregisterModularFeature();
		}
	};
}

IMPLEMENT_MODULE(UE::StylusInput::Private::FStylusInputModule, StylusInput);
