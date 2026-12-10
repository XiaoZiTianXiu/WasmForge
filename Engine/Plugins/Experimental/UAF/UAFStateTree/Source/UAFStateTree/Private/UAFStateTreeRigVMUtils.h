// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FInstancedPropertyBag;
struct FAnimNextFunctionReference;

namespace UE::UAF::StateTree
{
	struct FUtils
	{
#if WITH_EDITOR
		/** True if parameters or default values no longer match the function signature resolved from the reference. */
		static bool IsBindingOutDated(const FAnimNextFunctionReference& InFunctionRef, FInstancedPropertyBag& DefaultValues, FInstancedPropertyBag& Parameters);

		/** Repopulates parameters and default values from the function signature resolved from the reference. */
		static void RegenerateParameterPropertyBag(const FAnimNextFunctionReference& InFunctionRef, FInstancedPropertyBag& DefaultValues, FInstancedPropertyBag& Parameters, int32& ResultIndex);
#endif // WITH_EDITOR
	};
}
