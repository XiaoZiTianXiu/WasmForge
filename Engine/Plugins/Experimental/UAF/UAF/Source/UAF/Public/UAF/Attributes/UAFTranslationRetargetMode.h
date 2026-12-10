// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::UAF
{
	/**
	 * EUAFTranslationRetargetMode
	 *
	 * Per-bone translation retargeting mode. This is a lightweight UAF-owned mirror of the engine's
	 * EBoneTranslationRetargetingMode (Animation/Skeleton.h) so it can be referenced
	 * from widely-included UAF headers without pulling in the heavy Animation/Skeleton.h.
	 */
	enum class EUAFTranslationRetargetMode : uint8
	{
		// Use the translation from the animation data.
		Animation = 0,

		// Use the fixed translation from the skeleton's reference pose.
		Skeleton,

		// Use the translation from animation, but scale its length by the skeleton's proportions.
		AnimationScaled,

		// Use the translation from animation, but also play the difference from the retarget pose as an additive.
		AnimationRelative,

		// Apply delta orientation and scale from the reference pose.
		OrientAndScale,
	};
}
