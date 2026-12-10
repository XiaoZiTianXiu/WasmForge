// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFTestBindableTraitData.h"
#include "TraitCore/TraitBinding.h"

namespace UE::UAF
{
	AUTO_REGISTER_ANIM_TRAIT(FTestBindableTrait)
	GENERATE_ANIM_TRAIT_IMPLEMENTATION(FTestBindableTrait, NULL_ANIM_TRAIT_INTERFACE_ENUMERATOR, NULL_ANIM_TRAIT_INTERFACE_ENUMERATOR, NULL_ANIM_TRAIT_EVENT_ENUMERATOR)
}
