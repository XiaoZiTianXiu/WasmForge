// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IEyeTrackerModule.h"
#include "Modules/ModuleManager.h"

FName IEyeTrackerModule::GetModularFeatureName()
{
	static const FName EyeTrackerModularFeatureName("EyeTracker");
	return EyeTrackerModularFeatureName;
}


class FEyeTrackerModule : public IEyeTrackerModule
{
	virtual TSharedPtr< class IEyeTracker, ESPMode::ThreadSafe > CreateEyeTracker()
	{
		TSharedPtr<IEyeTracker, ESPMode::ThreadSafe> DummyVal = nullptr;
		return DummyVal;
	}

	FString GetModuleKeyName() const
	{
		return FString("Default");
	}

	virtual bool IsEyeTrackerConnected() const override { return false; }
};

IMPLEMENT_MODULE(FEyeTrackerModule, EyeTracker);

