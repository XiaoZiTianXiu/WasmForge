// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RigidPhysics/RigidShapeInstanceHandle.h"

#if UE_RIGIDPHYSICS_API_ENABLED

#include "RigidPhysics/RigidScene.h"

namespace UE::Physics
{
	FRigidShapeInstanceHandle::FRigidShapeInstanceHandle(const FRigidSceneId& InSceneId, const FRigidObjectId& InId)
		: Id(InId)
		, SceneId(InSceneId)
	{
	}

	const FRigidObjectId& FRigidShapeInstanceHandle::GetId() const
	{
		return Id;
	}
	const FRigidSceneId& FRigidShapeInstanceHandle::GetSceneId() const
	{
		return SceneId;
	}

	IRigidShapeInstance* FRigidShapeInstanceHandle::PinInternal(const IRigidScene* Scene) const
	{
		return Scene->GetShape(Id);
	}
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
