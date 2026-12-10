// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_AnimGen.h"

#include "AnimGenBehavior.h"
#include "AnimGenControl.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_AnimGen)

//////////////////////////////////////////////////////////////////////////
// Control Object
//////////////////////////////////////////////////////////////////////////

FRigVMFunction_AnimGenMakeControlObject_Execute()
{
	ControlObject = UAnimGenControls::MakeControlObject();
}

FRigVMFunction_AnimGenIsControlObjectValid_Execute()
{
	bIsValid = UAnimGenControls::IsControlObjectValid(ControlObject);
}

//////////////////////////////////////////////////////////////////////////
// Behavior Controls
//////////////////////////////////////////////////////////////////////////

FRigVMFunction_AnimGenMakeUncontrolledBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeUncontrolledBehaviorControl(ControlObject);
}

FRigVMFunction_AnimGenMakeIdleBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeIdleBehaviorControl(ControlObject);
}

FRigVMFunction_AnimGenMakeTrajectoryFollowBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeTrajectoryFollowBehaviorControl(
		ControlObject,
		TransformTrajectory,
		RootBoneTransform,
		TrajectorySampleNum,
		TrajectoryFutureTime,
		TrajectoryPastTime,
		TrajectoryForwardVector);
}

FRigVMFunction_AnimGenMakeMoveToTargetBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeMoveToTargetBehaviorControl(
		ControlObject,
		TargetLocation,
		TargetDirection,
		bUseTargetDirection,
		RootBoneTransform);
}

FRigVMFunction_AnimGenMakeTrajectoryInteractionBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeTrajectoryInteractionBehaviorControl(
		ControlObject,
		TransformTrajectory,
		RootBoneTransform,
		InteractionLocation,
		InteractionDirection,
		bInteractionActive,
		TrajectorySampleNum,
		TrajectoryFutureTime,
		TrajectoryPastTime,
		TrajectoryForwardVector);
}

FRigVMFunction_AnimGenMakeTaggedBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeTaggedBehaviorControlFromArrayView(ControlObject, BehaviorControlElement, DesiredTags);
}

FRigVMFunction_AnimGenMakeMultiBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeMultiBehaviorControl(ControlObject, Behavior, BehaviorControlElement);
}

FRigVMFunction_AnimGenMakeValidOptionalBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeValidOptionalBehaviorControl(ControlObject, BehaviorControlElement);
}

FRigVMFunction_AnimGenMakeNullOptionalBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeNullOptionalBehaviorControl(ControlObject);
}

FRigVMFunction_AnimGenMakeValidOptionalBehaviorControlOnCondition_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeValidOptionalBehaviorControlOnCondition(ControlObject, BehaviorControlElement, bCondition);
}

FRigVMFunction_AnimGenMakeEncodedBehaviorControl_Execute()
{
	ControlElement = UAnimGenBehaviorLibrary::MakeEncodedBehaviorControl(ControlObject, BehaviorControlElement);
}
