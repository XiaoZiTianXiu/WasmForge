// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNode.h"

class UAnimationAsset;

#define UE_API UAFANIMNODE_API

namespace UE::UAF::Notify
{
	/** Wraps InOutNode in an implicit injection site when Asset needs one. A node that fires the notifies of an asset calls it from PostMakeAnimNode. */
	UE_API void TryWrapWithImplicitInjectionSite(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode, const UAnimationAsset* Asset);

	/** Wraps InOutNode in an implicit injection site. */
	UE_API void WrapWithImplicitInjectionSite(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode);

	/** Moves the modifier in InOutNode inside the implicit injection site of its node bundle, when that site is below it. Does nothing outside a bundle. See: FUAFNodeBundleScope. */
	UE_API void MoveInsideNodeBundleInjectionSite(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode);
}

#undef UE_API
