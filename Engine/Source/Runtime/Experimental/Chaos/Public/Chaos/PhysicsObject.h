// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"

class IPhysicsProxyBase;
class FGeometryCollectionPhysicsProxy;

namespace Chaos
{
	/**
	 * The FPhysicsObject is effectively a reference to a single particle in the solver.
	 * It maintains this reference indirectly via the physics proxy. This object is meant to be usable on both the game thread and physics thread.
	 */
	struct FPhysicsObject;
	using FPhysicsObjectHandle = FPhysicsObject*;
	using FConstPhysicsObjectHandle = const FPhysicsObject*;
	using FPhysicsObjectId = int32;

	struct FPhysicsObjectDeleter
	{
		CHAOS_API void operator()(FPhysicsObjectHandle p);
	};
	using FPhysicsObjectUniquePtr = TUniquePtr<FPhysicsObject, FPhysicsObjectDeleter>;

} // namespace Chaos
