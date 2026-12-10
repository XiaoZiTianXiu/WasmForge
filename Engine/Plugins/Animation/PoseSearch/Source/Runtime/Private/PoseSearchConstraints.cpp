// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearch/PoseSearchConstraints.h"
#include "PoseSearch/PoseSearchAnimNotifies.h"

void FPoseSearchConstraint::Initialize(const UAnimNotifyState_PoseSearchConstraint* ConstraintNotifyState)
{
	FromSocketName = ConstraintNotifyState->FromSocketName;
	FromSocketRole = ConstraintNotifyState->FromSocketRole;
	ToSocketName = ConstraintNotifyState->ToSocketName;
	ToSocketRole = ConstraintNotifyState->ToSocketRole;
	TranslationWeight = ConstraintNotifyState->TranslationWeight;
	RotationWeight = ConstraintNotifyState->RotationWeight;
	RampUpTime = ConstraintNotifyState->RampUpTime;
	CoolDownTime = ConstraintNotifyState->CoolDownTime;
}

const FTransform* FPoseSearchConstraint::GetSocketTransform(UE::PoseSearch::FRole Role, FName SocketName) const
{
	if (FromSocketRole == Role && FromSocketName == SocketName)
	{
		return &FromSocketTransform;
	}

	if (ToSocketRole == Role && ToSocketName == SocketName)
	{
		return &ToSocketTransform;
	}

	return nullptr;
}