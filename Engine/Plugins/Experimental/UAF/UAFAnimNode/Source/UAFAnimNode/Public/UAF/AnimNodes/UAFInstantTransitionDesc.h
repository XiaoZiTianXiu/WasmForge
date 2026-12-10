// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

#include "UAFInstantTransitionDesc.generated.h"

namespace UE::UAF
{
	/**
	 * FUAFInstantTransitionDesc
	 *
	 * Replaces the source with the target on the same update, with no blend.
	 */
	USTRUCT(DisplayName = "Instant Transition")
	struct FUAFInstantTransitionDesc : public FUAFTransitionDesc
	{
		GENERATED_BODY()

		// FUAFTransitionDesc impl

		// Gives the target. The caller releases the source, and thus the source stops at once.
		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const override
		{
			return Target;
		}
	};
}
