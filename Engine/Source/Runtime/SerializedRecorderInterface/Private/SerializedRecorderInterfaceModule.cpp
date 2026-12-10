// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/Platform.h"
#include "ISerializedRecorder.h"
#include "ISerializedRecorderInterfaceModule.h"
#include "Modules/ModuleManager.h"
#include "UObject/NameTypes.h"

FName ISerializedRecorder::ModularFeatureName(TEXT("ModularFeature_SerialzedRecorder"));

class FSerializedRecorderInterfaceModule : public ISerializedRecorderInterfaceModule
{
public:
	
	// IModuleInterface interface
	virtual void StartupModule() override
	{
		
	}

	virtual bool SupportsDynamicReloading() override
	{
		return false;
	}

private:

};

IMPLEMENT_MODULE(FSerializedRecorderInterfaceModule, SerializedRecorderInterface);
