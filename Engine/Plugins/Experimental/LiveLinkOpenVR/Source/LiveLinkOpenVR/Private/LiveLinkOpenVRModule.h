// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"

namespace vr
{
	class IVRSystem;
}


DECLARE_LOG_CATEGORY_EXTERN(LogLiveLinkOpenVR, Log, All);


class FLiveLinkOpenVRModule : public IModuleInterface
{
public:
	static FLiveLinkOpenVRModule& Get()
	{
		return FModuleManager::Get().LoadModuleChecked<FLiveLinkOpenVRModule>(TEXT("LiveLinkOpenVR"));
	}

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	vr::IVRSystem* GetVrSystem();

private:
	bool LoadOpenVRLibrary();
	bool UnloadOpenVRLibrary();

private:
	void* OpenVRDLLHandle = nullptr;
	vr::IVRSystem* VrSystem = nullptr;
};
