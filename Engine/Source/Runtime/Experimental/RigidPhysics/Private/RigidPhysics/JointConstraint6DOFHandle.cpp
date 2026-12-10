// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RigidPhysics/JointConstraint6DOFHandle.h"

#if UE_RIGIDPHYSICS_API_ENABLED

#include "RigidPhysics/RigidLog.h"

namespace UE::Physics
{
	FJointConstraint6DOFHandle::FJointConstraint6DOFHandle(const FRigidSceneId& InSceneId, const FRigidObjectId& InConstraintId)
		: FJointConstraintHandle(InSceneId, InConstraintId)
	{
	}

	FJointConstraint6DOFHandle::FJointConstraint6DOFHandle(const FJointConstraintHandle& InHandle)
		: FJointConstraintHandle(InHandle)
	{
	}
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
