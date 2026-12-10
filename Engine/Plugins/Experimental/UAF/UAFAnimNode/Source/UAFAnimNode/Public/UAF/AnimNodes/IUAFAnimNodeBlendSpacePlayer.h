// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Vector.h"
#include "Templates/Function.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"

class UBlendSpace;

namespace UE::UAF
{
	struct IUAFAnimNodeTimeline;

	// Implemented by nodes that play a blend space, so a parent that made one from code can keep driving the
	// position it samples after construction (e.g. motion matching following an analog stick)
	struct IUAFAnimNodeBlendSpacePlayer
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFAnimNodeBlendSpacePlayer"));

		virtual ~IUAFAnimNodeBlendSpacePlayer() = default;

		// The blend space being played, null when there is none to play
		virtual const UBlendSpace* GetBlendSpace() const = 0;

		// The timeline of the blend space itself. A timeline found from above it can be a transition's or a mirror
		// node's, which report their own
		virtual const IUAFAnimNodeTimeline& GetTimeline() const = 0;

		// Sets the position to sample the blend space at (X and Y, Z is ignored)
		// This clears any existing bindings. A Blend Space Parameter Override above the player still wins.
		virtual void SetBlendParameters(const FVector& BlendParameters) = 0;

		// Puts a modifier, such as a mirror, over each sample. MakeModifier makes it over the node it is given.
		virtual void AddSampleModifier(FUAFAnimGraphUpdateContext& Context, TFunctionRef<FUAFAnimNodePtr(FUAFAnimGraphUpdateContext&, const FUAFAnimNodePtr&)> MakeModifier) = 0;
	};
}
