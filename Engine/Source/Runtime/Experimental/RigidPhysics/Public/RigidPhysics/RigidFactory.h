// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RigidPhysics/RigidFwd.h"

#if UE_RIGIDPHYSICS_API_ENABLED

#include "RigidPhysics/RigidTyped.h"

namespace UE::Physics
{
	class IRigidFactory
	{
	public:
		IRigidFactory() = default;
		virtual ~IRigidFactory() = default;

		virtual const FRigidTypeId& GetSceneTypeId() const = 0;
		virtual FRigidSceneHandle CreateScene(const FRigidDebugName& InName, const IRigidSceneSettings* InSettings) = 0;
		virtual void DestroyScene(const FRigidSceneHandle& InSceneHandle) = 0;
	};
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
