// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFSkipAnimOp.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSkipAnimOp)

namespace UE::UAF
{
	FUAFSkipAnimOp::FUAFSkipAnimOp()
		: FUAFAnimOp(0, 0)
	{
		InitializeAs<FUAFSkipAnimOp>();

		// The evaluation loops read the bit rather than call a virtual function on every AnimOp
		bIsSkipAnimOp = true;
	}
}
