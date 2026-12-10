// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimAssetParams.generated.h"

namespace UE::UAF
{
	UENUM(BlueprintType)
	enum class EAnimAssetLoopMode : uint8
	{
		/** Asset will use the looping value defined in the asset. */
		Auto,

		/** Asset will loop regardless of the value defined in the asset. */
		ForceLoop,

		/** Asset will NOT loop regardless of the value defined in the asset. */
		ForceNonLoop,
	};
}