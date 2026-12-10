// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TraitCore/ITraitInterface.h"

namespace UE::UAF
{
	/**
	 * IScopedTraitInterface
	 * 
	 * Base type for all scoped trait interfaces. Used for type safety.
	 */
	struct IScopedTraitInterface : ITraitInterface
	{
		DECLARE_ANIM_TRAIT_INTERFACE(IScopedTraitInterface)
	};
}
