// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RigidPhysics/RigidFwd.h"

#if UE_RIGIDPHYSICS_API_ENABLED

#include "RigidPhysics/JointConstraintHandle.h"
#include "RigidPhysics/RigidTyped.h"

namespace UE::Physics
{
	class UE_INTERNAL IJointConstraint : public IRigidTyped
	{
	public:
		UE_RIGIDPHYSICS_RIGIDTYPED_DECL(RIGIDPHYSICS_API, IJointConstraint);

		IJointConstraint() = default;
		virtual ~IJointConstraint() = default;

		UE_INTERNAL virtual FJointConstraintHandle GetHandle() const = 0;
	};
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
