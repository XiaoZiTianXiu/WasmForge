// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"

namespace UE::UAF
{
	struct IUAFTransitionNode;

	/**
	 * IUAFTransitionContainerNode
	 *
	 * Interface implemented by Nodes which use transitions, in order to be notified when the transition completes
	 */
	struct IUAFTransitionContainerNode
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFTransitionContainerNode"));

		virtual ~IUAFTransitionContainerNode() = default;

		// Called by transitions when they complete
		virtual void NotifyTransitionComplete(const IUAFTransitionNode& TransitionNode) = 0;
	};
	
}
