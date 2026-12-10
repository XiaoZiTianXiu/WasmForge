// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "Backends/ChaosMoverSubsystem.h"
#include "Backends/NetworkChaosMoverDataNetSerializer.h"
#include "Behaviors/ChaosMoverSimulationBehaviors.h"

class FChaosMoverModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
		// Force-link NetworkChaosMoverDataNetSerializer.cpp so its static Iris
		// serializer delegate is initialized before IrisCore freezes the registry.
		UE::Net::RegisterNetworkChaosMoverIrisSerializers();

		UChaosMoverSubsystem::OnPopulateBehaviors.AddLambda(
			[](UChaosMoverSubsystem& Subsystem)
			{
				Subsystem.RegisterBehavior(FName("CharacterDefaultInput"),    MakeShared<FChaosCharacterDefaultInputBehavior>());
				Subsystem.RegisterBehavior(FName("MovementSettingsOverride"), MakeShared<FChaosMovementSettingsOverrideBehavior>());
				Subsystem.RegisterBehavior(FName("CharacterFloor"),           MakeShared<FChaosCharacterFloorBehavior>());
				Subsystem.RegisterBehavior(FName("CharacterConstraint"),      MakeShared<FChaosCharacterConstraintBehavior>());
				Subsystem.RegisterBehavior(FName("KinematicActuation"),       MakeShared<FChaosKinematicActuationBehavior>());
			});
	}
};

IMPLEMENT_MODULE(FChaosMoverModule, ChaosMover)
