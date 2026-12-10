// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if (defined(__AUTORTFM) && __AUTORTFM)

#include "CallNest.h"

namespace AutoRTFM
{

template <typename TTryFunctor>
ETransactionStatus FCallNest::Try(const TTryFunctor& TryFunctor)
{
	AbortJump.TryCatch(
		[&]()
		{
			TryFunctor();
			AUTORTFM_ASSERT(Status == ETransactionStatus::Executing);
		},
		[&]() { AUTORTFM_ASSERT(Status != ETransactionStatus::Executing); });
	return Status;
}

}  // namespace AutoRTFM

#endif  // (defined(__AUTORTFM) && __AUTORTFM)
