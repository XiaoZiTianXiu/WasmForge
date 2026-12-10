// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "CameraAnimationSequencePlayer.h"

class FTemplateSequenceModule : public IModuleInterface
{
public:

	virtual void StartupModule() override
	{
		UCameraAnimationSequenceCameraStandIn::RegisterCameraStandIn();
	}

	virtual void ShutdownModule() override
	{
		UCameraAnimationSequenceCameraStandIn::UnregisterCameraStandIn();
	}
};

IMPLEMENT_MODULE(FTemplateSequenceModule, TemplateSequence);
