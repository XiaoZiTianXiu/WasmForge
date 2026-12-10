// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFRootTransform.h"

#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::UAF
{
	FTransform GetMeshTransformWorld(const FUAFMeshTransformComponent* InMeshTransform)
	{
		return InMeshTransform != nullptr ? InMeshTransform->GetMeshTransform() : FTransform::Identity;
	}

	FTransform GetRootTransformWorld(FUAFAnimGraphUpdateContext& Context, const FUAFMeshTransformComponent* InMeshTransform)
	{
		if (const FRootOffsetScope* RootOffset = Context.FindScoped<FRootOffsetScope>())
		{
			return RootOffset->RootTransformWorld;
		}
		return GetMeshTransformWorld(InMeshTransform);
	}
} // namespace UE::UAF
