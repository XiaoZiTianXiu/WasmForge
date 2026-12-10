// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "Misc/App.h"

#include "Video/Resources/VideoResourceCUDA.h"

class FNVCodecModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (FApp::CanEverRender())
		{
			FCUDAModule& Module = FModuleManager::LoadModuleChecked<FCUDAModule>("CUDA");
			
			Module.OnPostCUDAInit.AddLambda([]()
			{
				FAVDevice::GetHardwareDevice()->SetContext<FVideoContextCUDA>(
					MakeShared<FVideoContextCUDA>(
						FModuleManager::GetModuleChecked<FCUDAModule>("CUDA").GetCudaContext()));
			});
		}
	}
};

IMPLEMENT_MODULE(FNVCodecModule, NVCodecs);
