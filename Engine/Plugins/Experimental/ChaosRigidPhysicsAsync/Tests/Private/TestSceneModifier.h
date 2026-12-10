// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RigidPhysics/RigidModifier.h"

namespace Chaos::LowLevelTest
{
	class FTestRigidSceneModifier : public UE::Physics::IRigidSceneModifier
	{
	public:
		virtual void PreSimulate(const UE::Physics::FRigidContextGameRW& Context) override final
		{
			if (PreSimFunc)
			{
				PreSimFunc(Context);
			}
		}

		virtual void PreTick(const UE::Physics::FRigidContextSimRW& Context) override final
		{
			if (PreTickFunc)
			{
				PreTickFunc(Context);
			}
		}

		TFunction<void(const UE::Physics::FRigidContextGameRW&)> PreSimFunc;
		TFunction<void(const UE::Physics::FRigidContextSimRW&)> PreTickFunc;
	};
} // namespace Chaos::LowLevelTest