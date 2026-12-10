// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMCore/RigVMStruct.h"

#include "AnimGenControl.h"

#include "Animation/TrajectoryTypes.h"

#include "RigUnit_AnimGen.generated.h"

#define UE_API UAFANIMGEN_API

/*
 * The base class for all AnimGen functions
 */
USTRUCT(meta = (Abstract, Category = "AnimGen", NodeColor = "0.83077 0.846873 0.049707", DocumentationPolicy = "Strict"))
struct FRigVMFunction_AnimGenBase : public FRigVMStruct
{
	GENERATED_BODY()
};

/*
 * Base class for all AnimGen rig units
 */
USTRUCT(meta = (Abstract, ExecuteContext = "FRigVMExecuteContext", Category = "AnimGen", NodeColor = "0.83077 0.846873 0.049707", DocumentationPolicy = "Strict"))
struct FRigUnit_AnimGenBase : public FRigVMStruct
{
	GENERATED_BODY()

	// The execution result
	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FRigVMExecuteContext ExecuteContext;
};


//////////////////////////////////////////////////////////////////////////
// Control Object
//////////////////////////////////////////////////////////////////////////

// Make a new control object
USTRUCT(meta = (DisplayName = "Make Control Object"))
struct FRigVMFunction_AnimGenMakeControlObject : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Output Control Object
	UPROPERTY(meta = (Output))
	FAnimGenControlObject ControlObject;
};

// Check if a control object is valid
USTRUCT(meta = (DisplayName = "Is Control Object Valid"))
struct FRigVMFunction_AnimGenIsControlObjectValid : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Input Control Object
	UPROPERTY(meta = (Input))
	FAnimGenControlObject ControlObject;

	// Output Valid
	UPROPERTY(meta = (Output))
	bool bIsValid = false;
};


//////////////////////////////////////////////////////////////////////////
// Behavior Controls
//////////////////////////////////////////////////////////////////////////

// Make a control object element for the Uncontrolled Behavior
USTRUCT(meta = (DisplayName = "Make Uncontrolled Behavior Control"))
struct FRigVMFunction_AnimGenMakeUncontrolledBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a control object element for the Idle Behavior
USTRUCT(meta = (DisplayName = "Make Idle Behavior Control"))
struct FRigVMFunction_AnimGenMakeIdleBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a control object element for the Trajectory Following Behavior
USTRUCT(meta = (DisplayName = "Make Trajectory Follow Behavior Control"))
struct FRigVMFunction_AnimGenMakeTrajectoryFollowBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Transform Trajectory to follow
	UPROPERTY(meta = (Input))
	FTransformTrajectory TransformTrajectory;

	// Root Bone Transform
	UPROPERTY(meta = (Input))
	FTransform RootBoneTransform = FTransform::Identity;

	// Number of samples to use for the trajectory
	UPROPERTY(meta = (Input))
	int32 TrajectorySampleNum = 4;

	// Future lookahead time for the trajectory
	UPROPERTY(meta = (Input, ForceUnits = "s"))
	float TrajectoryFutureTime = 1.0f;

	// Past time for the trajectory
	UPROPERTY(meta = (Input, ForceUnits = "s"))
	float TrajectoryPastTime = 0.0f;

	// Local root forward vector for the trajectory
	UPROPERTY(meta = (Input))
	FVector TrajectoryForwardVector = FVector::RightVector;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a control object element for the Move To Target Behavior
USTRUCT(meta = (DisplayName = "Make Move To Target Behavior Control"))
struct FRigVMFunction_AnimGenMakeMoveToTargetBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Target location to move towards
	UPROPERTY(meta = (Input))
	FVector TargetLocation = FVector::ZeroVector;

	// Target facing direction
	UPROPERTY(meta = (Input))
	FVector TargetDirection = FVector::ForwardVector;

	// If to use the target facing direction
	UPROPERTY(meta = (Input))
	bool bUseTargetDirection = false;

	// Root Bone Transform
	UPROPERTY(meta = (Input))
	FTransform RootBoneTransform = FTransform::Identity;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a control object element for the Trajectory Interaction Behavior
USTRUCT(meta = (DisplayName = "Make Trajectory Interaction Behavior Control"))
struct FRigVMFunction_AnimGenMakeTrajectoryInteractionBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Transform Trajectory to follow
	UPROPERTY(meta = (Input))
	FTransformTrajectory TransformTrajectory;

	// Root Bone Transform
	UPROPERTY(meta = (Input))
	FTransform RootBoneTransform = FTransform::Identity;

	// Interaction location
	UPROPERTY(meta = (Input))
	FVector InteractionLocation = FVector::ZeroVector;

	// Interaction facing direction
	UPROPERTY(meta = (Input))
	FVector InteractionDirection = FVector::ForwardVector;

	// If the interaction is active
	UPROPERTY(meta = (Input))
	bool bInteractionActive = false;

	// Number of samples to use for the trajectory
	UPROPERTY(meta = (Input))
	int32 TrajectorySampleNum = 4;

	// Future lookahead time for the trajectory
	UPROPERTY(meta = (Input, ForceUnits = "s"))
	float TrajectoryFutureTime = 1.0f;

	// Past time for the trajectory
	UPROPERTY(meta = (Input, ForceUnits = "s"))
	float TrajectoryPastTime = 0.0f;

	// Local root forward vector for the trajectory
	UPROPERTY(meta = (Input))
	FVector TrajectoryForwardVector = FVector::RightVector;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a control object element for the Tagged Behavior
USTRUCT(meta = (DisplayName = "Make Tagged Behavior Control"))
struct FRigVMFunction_AnimGenMakeTaggedBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Control element of the sub-behavior
	UPROPERTY(meta = (Input))
	FAnimGenControlObjectElement BehaviorControlElement;

	// Desired tags
	UPROPERTY(meta = (Input))
	TArray<FName> DesiredTags;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a control object element for the Multi Behavior
USTRUCT(meta = (DisplayName = "Make Multi Behavior Control"))
struct FRigVMFunction_AnimGenMakeMultiBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Name of the sub-behavior
	UPROPERTY(meta = (Input))
	FName Behavior = NAME_None;

	// Control element of the sub-behavior
	UPROPERTY(meta = (Input))
	FAnimGenControlObjectElement BehaviorControlElement;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a valid control object element for the Optional Behavior
USTRUCT(meta = (DisplayName = "Make Valid Optional Behavior Control"))
struct FRigVMFunction_AnimGenMakeValidOptionalBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Control element of the sub-behavior
	UPROPERTY(meta = (Input))
	FAnimGenControlObjectElement BehaviorControlElement;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a null control object element for the Optional Behavior
USTRUCT(meta = (DisplayName = "Make Null Optional Behavior Control"))
struct FRigVMFunction_AnimGenMakeNullOptionalBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a valid control object element for the Optional Behavior if the condition is true, otherwise a null element
USTRUCT(meta = (DisplayName = "Make Valid Optional Behavior Control On Condition"))
struct FRigVMFunction_AnimGenMakeValidOptionalBehaviorControlOnCondition : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Control element of the sub-behavior
	UPROPERTY(meta = (Input))
	FAnimGenControlObjectElement BehaviorControlElement;

	// Condition determining if the optional control is valid
	UPROPERTY(meta = (Input))
	bool bCondition = false;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

// Make a control object element for the Encoded Behavior
USTRUCT(meta = (DisplayName = "Make Encoded Behavior Control"))
struct FRigVMFunction_AnimGenMakeEncodedBehaviorControl : public FRigVMFunction_AnimGenBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// Control Object to add the control element to
	UPROPERTY(meta = (Input, Output))
	FAnimGenControlObject ControlObject;

	// Control element of the sub-behavior
	UPROPERTY(meta = (Input))
	FAnimGenControlObjectElement BehaviorControlElement;

	// Output Control Object Element
	UPROPERTY(meta = (Output))
	FAnimGenControlObjectElement ControlElement;
};

#undef UE_API
