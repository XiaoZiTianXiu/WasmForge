// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimCurveTypes.h"
#include "Animation/NamedValueArray.h"
#include "Containers/ArrayView.h"
#include "HierarchyTableBlendProfile.h"
#include "Templates/Function.h"

#define UE_API UAF_API

namespace UE::UAF
{
	class FValueBundle;

	// Gives the root motion attribute the weight of the root bone, like it has in the bone hierarchy.
	// The bone and transform attribute weights must already be in PerValueWeights.
	void SetRootMotionWeightFromRootBone(FValueBundle& PerValueWeights);

	// Fills the weights of every curve and non-bone attribute in PerValueWeights from the entries of a skeleton hierarchy table.
	// Values without an entry get DefaultWeight, except root motion, which follows the root bone.
	// Values with an entry get MapEntryWeight applied to the entry's value.
	// Attribute entries are matched by name in every typed set and take priority over the root bone for root motion.
	// The bone weights must already be in PerValueWeights.
	UE_API void PopulateCurveAndAttributeWeights(
		FValueBundle& PerValueWeights,
		const UE::Anim::TNamedValueArray<FDefaultAllocator, UE::Anim::FCurveElement>& CurveWeights,
		TConstArrayView<FBlendProfileStandaloneCachedData::FMaskedAttributeWeight> AttributeWeights,
		float DefaultWeight,
		TFunctionRef<float(float)> MapEntryWeight);
}

#undef UE_API
