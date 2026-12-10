// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "IMassCharacterTrajectoryModule.h"


class FMassCharacterTrajectoryModule : public IMassCharacterTrajectoryModule
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE(FMassCharacterTrajectoryModule, MassCharacterTrajectory)


void FMassCharacterTrajectoryModule::StartupModule()
{
}


void FMassCharacterTrajectoryModule::ShutdownModule()
{
}
