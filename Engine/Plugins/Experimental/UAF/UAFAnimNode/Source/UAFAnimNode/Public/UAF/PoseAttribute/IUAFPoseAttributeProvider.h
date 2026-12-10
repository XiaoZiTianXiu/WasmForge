// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"

#define UE_API UAFANIMNODE_API

struct FUAFPoseAttributeRequestComponent;

namespace UE::UAF
{
	class FUAFAnimNode;
	struct FUAFPoseAttributeRequestsView;

	/**
	 * Interface for anim nodes whose op fulfills pose-attribute requests
	 *
	 * Utilizes PoseAttributeRequestComponent to get an up to date view of current requests.
	 */
	struct IUAFPoseAttributeProvider
	{
		// The requests our node should try to resolve into the value bundle if possible
		template<typename NodeType>
		[[nodiscard]] const FUAFPoseAttributeRequestsView* GetPoseAttributeRequestsView(const NodeType& InSourceNode)
		{
			static_assert(std::is_base_of_v<IUAFNodeComponentCache<FUAFPoseAttributeRequestComponent>, NodeType>,
				"Pose attribute provider nodes must use IUAFNodeComponentCache.");

			const IUAFNodeComponentCache<FUAFPoseAttributeRequestComponent>& ComponentCache = InSourceNode;
			return GetPoseAttributeRequestsView(ComponentCache.GetCachedComponent(), InSourceNode);
		}

	private:
		// Non-template core: revision-guarded resolve against the node's cached component.
		[[nodiscard]] UE_API const FUAFPoseAttributeRequestsView* GetPoseAttributeRequestsView(FUAFPoseAttributeRequestComponent* InComponent, const FUAFAnimNode& InSourceNode);

		/** Last resolved request view. Component-owned & valid until the next registration change. */
		const FUAFPoseAttributeRequestsView* PoseAttributeRequestCachedView = nullptr;

		/** Component registration revision the cached view was resolved at. Re-resolves on mismatch. */
		int32 PoseAttributeRequestCachedRevision = INDEX_NONE;
	};
}

#undef UE_API
