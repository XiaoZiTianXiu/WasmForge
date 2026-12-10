// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UObject/ObjectMacros.h"

#include "UAFNotifyInjectedModifierDesc.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFNotifyInjectedModifierDesc
	 *
	 * Base for what a UUAFSpawnModifierNotifyState injects at a FUAFNotifyInjectionSiteAnimNode.
	 * A modifier opts into notify injection with a derived type that wraps its own desc, as a transition does with FUAFTransitionDesc.
	 *
	 * The site splices the node in and out of the live chain below it.
	 * That only works for a single modifier that takes the chain as its child.
	 * A modifier tree, or a modifier that builds its own input, does not fit, and so has no derived type.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFNotifyInjectedModifierDesc
	{
		GENERATED_BODY()

		virtual ~FUAFNotifyInjectedModifierDesc() = default;

		/**
		 * Makes the modifier node, with Child as its child.
		 * Child is the chain below the site, and is never null.
		 * The wrapped desc must carry no Input, because Child takes its place.
		 *
		 * Return the modifier itself, with no node above it and none between it and Child.
		 * The site refuses any other result, including null.
		 * It then takes Child back and keeps its chain as it was, and the nodes made here are destroyed.
		 *
		 * The site keeps this desc in a FUAFAnimNodeDescContainer, the parent of the node, for as long as the node lives.
		 * The node can thus keep a reference into the wrapped desc, as most nodes do, and read it up to its destructor.
		 */
		[[nodiscard]] UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child) const;
	};
}

#undef UE_API
