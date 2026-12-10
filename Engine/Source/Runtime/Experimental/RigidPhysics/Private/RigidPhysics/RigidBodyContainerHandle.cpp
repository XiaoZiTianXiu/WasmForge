// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RigidPhysics/RigidBodyContainerHandle.h"

#include "RigidPhysics/RigidScene.h"

#if UE_RIGIDPHYSICS_API_ENABLED

namespace UE::Physics
{
	FRigidBodyContainerHandle::FRigidBodyContainerHandle(const FRigidSceneId& InSceneId, const FRigidObjectId& InBodyContainerId)
		: BodyContainerId(InBodyContainerId)
		, SceneId(InSceneId)
	{
	}

	void FRigidBodyContainerHandle::Reset()
	{
		BodyContainerId.Reset();
		SceneId.Reset();
	}

	const FRigidObjectId& FRigidBodyContainerHandle::GetId() const
	{
		return BodyContainerId;
	}

	const FRigidSceneId& FRigidBodyContainerHandle::GetSceneId() const
	{
		return SceneId;
	}

	IRigidBodyContainer* FRigidBodyContainerHandle::PinInternal(const IRigidScene* InScene) const
	{
		return InScene->GetBodyContainer(GetId());
	}
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
