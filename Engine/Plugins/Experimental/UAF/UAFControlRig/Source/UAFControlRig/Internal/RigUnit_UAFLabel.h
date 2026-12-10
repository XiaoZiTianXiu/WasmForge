// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rigs/RigHierarchyDefines.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "Units/RigUnit.h"

#include "RigUnit_UAFLabel.generated.h"

USTRUCT(meta = (Abstract, Category = "UAF|Labels", NodeColor = "0.05 0.25 0.25", Keywords = "UAF,Label,AbstractSkeleton", Varying))
struct FRigUnit_ResolveUAFLabelBase : public FRigUnit
{
	GENERATED_BODY()

	// True if the label resolved and the corresponding value was read off the pose.
	UPROPERTY(meta = (Output))
	bool Found = false;
};

USTRUCT(meta = (DisplayName = "Resolve UAF Label", TemplateName = "ResolveUAFLabel"))
struct FRigUnit_ResolveUAFLabel_Float : public FRigUnit_ResolveUAFLabelBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input, HideSubPins))
	FUAFFloatLabelBinding Label;

	UPROPERTY(meta = (Output))
	float Value = 0.0f;
};

USTRUCT(meta = (DisplayName = "Resolve UAF Label", TemplateName = "ResolveUAFLabel"))
struct FRigUnit_ResolveUAFLabel_Integer : public FRigUnit_ResolveUAFLabelBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input, HideSubPins))
	FUAFIntegerLabelBinding Label;

	UPROPERTY(meta = (Output))
	int32 Value = 0;
};

USTRUCT(meta = (DisplayName = "Resolve UAF Label", TemplateName = "ResolveUAFLabel"))
struct FRigUnit_ResolveUAFLabel_Vector : public FRigUnit_ResolveUAFLabelBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input, HideSubPins))
	FUAFVectorLabelBinding Label;

	UPROPERTY(meta = (Output))
	FVector Value = FVector::ZeroVector;
};

USTRUCT(meta = (DisplayName = "Resolve UAF Label", TemplateName = "ResolveUAFLabel"))
struct FRigUnit_ResolveUAFLabel_Quaternion : public FRigUnit_ResolveUAFLabelBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input, HideSubPins))
	FUAFQuaternionLabelBinding Label;

	UPROPERTY(meta = (Output))
	FQuat Value = FQuat::Identity;
};

USTRUCT(meta = (DisplayName = "Resolve UAF Label", TemplateName = "ResolveUAFLabel"))
struct FRigUnit_ResolveUAFLabel_Transform : public FRigUnit_ResolveUAFLabelBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input, HideSubPins))
	FUAFTransformLabelBinding Label;

	UPROPERTY(meta = (Output))
	FTransform Value = FTransform::Identity;
};

// BoneTransform labels can be read as either its FTransform value or its FRigElementKey.
// This rig unit is for reading as a FTransform.
USTRUCT(meta = (DisplayName = "Resolve UAF Label", TemplateName = "ResolveUAFLabel"))
struct FRigUnit_ResolveUAFLabel_BoneTransform : public FRigUnit_ResolveUAFLabelBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input, HideSubPins))
	FUAFBoneTransformLabelBinding Label;

	UPROPERTY(meta = (Output))
	FTransform Value = FTransform::Identity;
};

// BoneTransform labels can be read as either its FTransform value or its FRigElementKey.
// This rig unit is for reading as a concrete rig element key.
// Can be used to feed an effector such as a LookAt target.
USTRUCT(meta = (DisplayName = "Resolve UAF Label", TemplateName = "ResolveUAFLabel"))
struct FRigUnit_ResolveUAFLabel_BoneKey : public FRigUnit_ResolveUAFLabelBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input, HideSubPins))
	FUAFBoneTransformLabelBinding Label;

	// The resolved bone element key. Invalid if the label is unbound or names a bone absent from the rig hierarchy.
	UPROPERTY(meta = (Output))
	FRigElementKey Value;
};