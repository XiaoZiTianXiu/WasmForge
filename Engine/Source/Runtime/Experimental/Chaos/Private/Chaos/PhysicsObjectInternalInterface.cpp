// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/PhysicsObjectInternalInterface.h"

namespace Chaos
{
	FReadPhysicsObjectInterface_Internal FPhysicsObjectInternalInterface::GetRead()
	{
		return CreateReadInterface<EThreadContext::Internal>();
	}

	FWritePhysicsObjectInterface_Internal FPhysicsObjectInternalInterface::GetWrite()
	{
		return CreateWriteInterface<EThreadContext::Internal>();
	}
}