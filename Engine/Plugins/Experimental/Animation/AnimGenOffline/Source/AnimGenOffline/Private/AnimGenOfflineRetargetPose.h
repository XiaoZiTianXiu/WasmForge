// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "UObject/NameTypes.h"

class UIKRetargeter;
class UIKRetargeterController;

namespace UE::AnimGenOffline
{
	/**
	 * Completes an automatic target pose using unambiguous mapped child directions for single bone chains.
	 * Descendants are realigned in hierarchy order, while template exclusions retain their offsets.
	 * @param Retargeter Retargeter whose target retarget pose is completed.
	 * @param Controller Controller of that retargeter.
	 * @param ExcludedBones Target bones that keep their offset and are left out of the descendant realignment.
	 * @param ElevationOnlyBones Target bones that only take over how far the source bone points up or down,
	 *        and keep the horizontal direction they have in the current retarget pose. Up is the Z axis of the
	 *        mesh. A bone that points straight up or down has no horizontal direction and aligns fully.
	 */
	void AlignSingleBoneRetargetChains(
		UIKRetargeter& Retargeter,
		const UIKRetargeterController& Controller,
		TConstArrayView<FName> ExcludedBones,
		TConstArrayView<FName> ElevationOnlyBones = {});
}

