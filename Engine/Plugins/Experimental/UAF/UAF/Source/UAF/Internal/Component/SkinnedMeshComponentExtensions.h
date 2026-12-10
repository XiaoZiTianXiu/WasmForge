// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Math/MathFwd.h"
#include "LODPose.h"

class USkinnedMeshComponent;

namespace UE::Anim::Private
{
	// When enabled, render data updates are deferred to the end of the frame (same as AnimBP)
	// Useful to kick of renderer sooner, resulting in lower overall critical path frame times
	extern bool GUseDeferredRenderDataUpdate;
}

namespace UE::Anim
{

// Extensions to skinned meshes that are not public API yet
struct FSkinnedMeshComponentExtensions
{
	// Converts local to component space, flips buffers, updates bounds and dispatches to renderer
	static UAF_API void CompleteAndDispatch(
		USkinnedMeshComponent* InComponent,
		const UE::UAF::FLODPoseHeap& InLODPose,
		TUniqueFunction<void(USkinnedMeshComponent*)>&& InGameThreadCallback);
};

}
