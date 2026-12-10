// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ISecuritySandboxModule.h"
#include "PlatformSecuritySandbox.h"
#include "Templates/SharedPointer.h"

DEFINE_LOG_CATEGORY(LogSecuritySandbox);

class FSecuritySandboxModule : public ISecuritySandboxModule
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	virtual void RestrictSelf() override;
	virtual bool IsEnabled() override;
	
private:
	TSharedPtr<FPlatformSecuritySandbox> PlatformSecuritySandbox;
};

void FSecuritySandboxModule::StartupModule()
{
	if (!PlatformSecuritySandbox)
	{
		PlatformSecuritySandbox = MakeShared<FPlatformSecuritySandbox>();
		PlatformSecuritySandbox->Init();
	}
}

void FSecuritySandboxModule::ShutdownModule()
{
	PlatformSecuritySandbox = nullptr;
}

void FSecuritySandboxModule::RestrictSelf()
{
	if (!PlatformSecuritySandbox)
	{
		// This should never happen.
		UE_LOGF(LogSecuritySandbox, Error, "RestrictSelf called with no PlatformSecuritySandbox instance available");
		checkNoEntry();
		return;
	}

	PlatformSecuritySandbox->RestrictSelf();
}

bool FSecuritySandboxModule::IsEnabled()
{
	return PlatformSecuritySandbox->IsEnabled();
}

IMPLEMENT_MODULE(FSecuritySandboxModule, SecuritySandbox)
