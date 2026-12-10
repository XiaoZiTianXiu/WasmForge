// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"

struct FUAFMeshTransformComponent;

namespace UE::UAF
{
	class FUAFAnimGraphUpdateContext;

	/** Offset Root Bone pushes this so the nodes beneath it see its simulated root. */
	struct FRootOffsetScope
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("FRootOffsetScope"));

		/** World-space root from the last evaluation, or the mesh transform while the offset is inactive. */
		FTransform RootTransformWorld = FTransform::Identity;
	};

	/** Returns the mesh's world transform, or identity without a mesh transform component. */
	[[nodiscard]] UAFANIMNODE_API FTransform GetMeshTransformWorld(const FUAFMeshTransformComponent* InMeshTransform);

	/** Returns the nearest Offset Root Bone's simulated root, else the mesh's world transform. */
	[[nodiscard]] UAFANIMNODE_API FTransform GetRootTransformWorld(FUAFAnimGraphUpdateContext& Context, const FUAFMeshTransformComponent* InMeshTransform);
} // namespace UE::UAF
