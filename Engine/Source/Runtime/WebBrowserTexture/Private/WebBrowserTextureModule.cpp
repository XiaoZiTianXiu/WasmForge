// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebBrowserTextureModule.h"


class FWebBrowserTextureModule : public IWebBrowserTextureModule
{
private:
	// IModuleInterface Interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE( FWebBrowserTextureModule, WebBrowserTexture );

void FWebBrowserTextureModule::StartupModule()
{
}

void FWebBrowserTextureModule::ShutdownModule()
{
}
