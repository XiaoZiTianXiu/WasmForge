// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "MetaHumanFaceContourTrackerStyle.h"

class FMetaHumanFaceContourTrackerModule
	: public IModuleInterface
{
public:

	//~ IModuleInterface interface
	virtual void StartupModule() override
	{
		FMetaHumanFaceContourTrackerStyle::Register();
	}

	virtual void ShutdownModule() override
	{
		FMetaHumanFaceContourTrackerStyle::Unregister();
	}
};

IMPLEMENT_MODULE(FMetaHumanFaceContourTrackerModule, MetaHumanFaceContourTracker)