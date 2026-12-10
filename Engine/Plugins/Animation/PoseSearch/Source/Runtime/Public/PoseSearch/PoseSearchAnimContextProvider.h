// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "Math/Transform.h"
#include "Misc/CoreMiscDefines.h"
#include "UObject/NameTypes.h"

class UObject;

namespace UE::PoseSearch
{

// Lets non-actor anim context objects (e.g. scene graph entity hosts) supply the world transform that
// PoseSearch utilities would otherwise derive from an owning actor or skeletal mesh component.
// Register implementations with IModularFeatures; queries can come from worker threads during animation update.
class UE_EXPERIMENTAL(5.8, "IPoseSearchAnimContextTransformProvider is experimental and may change or be removed without warning.")
	IPoseSearchAnimContextTransformProvider : public IModularFeature
{
public:
	static inline FName FeatureName = "PoseSearchAnimContextTransformProvider";

	virtual ~IPoseSearchAnimContextTransformProvider() = default;

	// Returns the world transform for AnimContext, or nullptr when this provider does not recognize it.
	// The returned reference must remain valid for the duration of the animation update.
	virtual const FTransform* GetAnimContextTransform(const UObject* AnimContext) const = 0;
};

} // namespace UE::PoseSearch
