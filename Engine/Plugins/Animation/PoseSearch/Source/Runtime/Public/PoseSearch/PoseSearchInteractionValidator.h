// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimTypes.h"

#define UE_API POSESEARCH_API

namespace UE::PoseSearch
{
#if ENABLE_ANIM_DEBUG
struct FInteractionIsland;

// Experimental, this feature might be removed without warning, not for production use
struct FInteractionValidator
{
	UE_API explicit FInteractionValidator(const UObject* AnimContext);
	UE_API explicit FInteractionValidator(FInteractionIsland* InValidatingIsland);
	UE_API ~FInteractionValidator();

	const UObject* ValidatingAnimContext = nullptr;
	FInteractionIsland* ValidatingIsland = nullptr;
	// Set by the constructors when the PoseSearch.Interaction.EnableValidator CVar is false so
	// the destructor knows to skip its counter bookkeeping.
	bool bSkipValidation = false;
};

#define CheckInteractionThreadSafety(ValidationContext) const FInteractionValidator InteractionValidator(ValidationContext)
#else
#define CheckInteractionThreadSafety(ValidationContext)
#endif // ENABLE_ANIM_DEBUG

} // namespace UE::PoseSearch

#undef UE_API
