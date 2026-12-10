// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Chaos/PhysicsObjectInterface.h"

namespace Chaos
{
	class FPhysicsObjectInternalInterface : public Chaos::FPhysicsObjectInterface
	{
	public:
		static CHAOS_API FReadPhysicsObjectInterface_Internal GetRead();
		static CHAOS_API FWritePhysicsObjectInterface_Internal GetWrite();
	};
}
