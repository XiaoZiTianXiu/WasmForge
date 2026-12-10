// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/HttpManager.h"
#include "HttpModule.h"

namespace BuildPatchServices
{
	class FBPSHttpManager
		: public IHttpManager
	{
	public:
		FBPSHttpManager();
		~FBPSHttpManager();

		// IHttpManager interface begin.
		virtual TSharedRef<IHttpRequest, ESPMode::ThreadSafe> CreateRequest() override;
		// IHttpManager interface end.

	private:
		FHttpModule& HttpModule;
	};

	FBPSHttpManager::FBPSHttpManager()
		: HttpModule(FHttpModule::Get())
	{
	}

	FBPSHttpManager::~FBPSHttpManager()
	{
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> FBPSHttpManager::CreateRequest()
	{
		return HttpModule.CreateRequest();
	}

	IHttpManager* FHttpManagerFactory::Create()
	{
		return new FBPSHttpManager();
	}
}