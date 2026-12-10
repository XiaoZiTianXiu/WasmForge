// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MoverAnimNextModule.h"

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "RigVMCore/RigVMRegistry.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverComponent.h"
#include "MoverPoseSearchTrajectoryPredictor.h"
#include "Animation/TrajectoryTypes.h"

#include "Modules/ModuleManager.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "UAFMoverChaosHost.h"
#include "UAFMoverKinematicHost.h"
#include "UAFMoverLog.h"
#include "UAFMoverTypes.h"

DEFINE_LOG_CATEGORY(LogUAFMover);


void FMoverAnimNextModule::StartupModule()
{	
	static UScriptStruct* const AllowedStructTypes[] =
	{
		FMoverPredictTrajectoryParams::StaticStruct(),	// Todo: remove
		FTrajectorySampleInfo::StaticStruct(),			// Todo: remove
		FPoseSearchTrajectoryData::StaticStruct(),
		FTransformTrajectory::StaticStruct(),
		TBaseStructure<FFrameRate>::Get(),
		// Types the Mover step units put on pins, so graphs can hold them in variables too
		FUAFMoverStepContext::StaticStruct(),
		FTransformTrajectorySample::StaticStruct(),
		FFloorCheckResult::StaticStruct(),
		FGameplayTagContainer::StaticStruct(),
	};

	static TPair<UClass*, FRigVMRegistry::ERegisterObjectOperation> const AllowedObjectTypes[] =
	{
		{ UMoverComponent::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
		{ UMoverTrajectoryPredictor::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
	};

	FRigVMRegistry& RigVMRegistry = FRigVMRegistry::Get();
	RigVMRegistry.RegisterStructTypes(AllowedStructTypes);
	RigVMRegistry.RegisterObjectTypes(AllowedObjectTypes);

	UE::UAF::Mover::RegisterChaosHostFactory();
	UE::UAF::Mover::RegisterKinematicHostFactory();

}

void FMoverAnimNextModule::ShutdownModule()
{
	UE::UAF::Mover::UnregisterKinematicHostFactory();
	UE::UAF::Mover::UnregisterChaosHostFactory();
}

IMPLEMENT_MODULE(FMoverAnimNextModule, MoverAnimNext)