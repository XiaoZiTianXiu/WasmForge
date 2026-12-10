// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"

struct FBindableFloat;

namespace UE::UAF
{
	/**
	 * IUAFNodeContentState
	 *
	 * Interface implemented by nodes which can run out of content to play, e.g. an override slot without a request.
	 * A parent, e.g. a layer, uses it to show and hide the node.
	 * While inactive, such a node can hold its last content alive so the parent can fade it out, see ReleaseHeldContent.
	 */
	struct IUAFNodeContentState
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFNodeContentState"));

		virtual ~IUAFNodeContentState() = default;

		// Whether this node has valid content to play.
		virtual bool IsActive() const = 0;

		// Drops content held while inactive. Takes effect in the node's next PreUpdate.
		virtual void ReleaseHeldContent() = 0;

		// How long a parent should take to fade the node in or out after IsActive changed. Unset lets the parent choose.
		// This lets the child node push blend duration overrides to the parent if required.
		virtual TOptional<float> GetChildFadeDurationOverride() const { return TOptional<float>(); }

		// How long the parent fades the node out when GetChildFadeDurationOverride is unset.
		// Can be used by nodes to time things like AutoBlendOut.
		// The node keeps a reference to Duration, which must outlive it.
		virtual void SetParentFadeOutDurationBinding(const FBindableFloat& Duration) { }
	};
}
