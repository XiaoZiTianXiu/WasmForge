// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"

#include "UAFTransitionDesc.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFTransitionDesc
	 *
	 * Base structure for blend transition shared data
	 */
	USTRUCT(BlueprintType, meta=(Hidden, ShowTooltip=true))
	struct FUAFTransitionDesc
	{
		GENERATED_BODY()

		virtual ~FUAFTransitionDesc() = default;

		[[nodiscard]] UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const;

		// The length of the blend in seconds.
		//
		// Read this length before you create the transition. For example, to make a blend out stop at
		// the last frame of an asset, use the length to calculate when to start the blend.
		//
		// A value of zero shows that the length is not known or it is instantaneous.
		[[nodiscard]] virtual float GetDuration(FUAFAnimGraphUpdateContext& Context) const { return 0.0f; }
	};

	// The values of the transition that MakeDefaultTransitionDesc gives. A new Simple Transition starts with
	// the same values. They match the defaults of Blend Poses by Bool in an Anim Blueprint.
	inline constexpr float DefaultTransitionDuration = 0.1f;
	inline constexpr EAlphaBlendOption DefaultTransitionBlendOption = UE::Anim::DefaultBlendOption;

	// Gives the transition that a required transition property holds by default: a Simple Transition that
	// uses DefaultTransitionDuration and DefaultTransitionBlendOption. FUAFBlendStackNode::TransitionTo uses
	// the same blend when it receives no transition.
	//
	// A transition property that the user must set has the NoClear specifier and uses this value as its
	// default. The picker then does not show 'None'. A property that only overrides a transition from
	// somewhere else can be empty. The name of such a property ends with 'Override'.
	[[nodiscard]] UE_API TInstancedStruct<FUAFTransitionDesc> MakeDefaultTransitionDesc();

	// Gives the transition that MakeDefaultTransitionDesc copies. Use it when code has no transition, for
	// example in FUAFBlendStackNode::TransitionTo. It needs no allocation, and it is safe to read on any thread.
	[[nodiscard]] UE_API const FUAFTransitionDesc& GetDefaultTransitionDesc();
}

#undef UE_API
