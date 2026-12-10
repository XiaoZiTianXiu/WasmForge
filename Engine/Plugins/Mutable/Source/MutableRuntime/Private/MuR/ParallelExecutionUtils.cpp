// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <MuR/ParallelExecutionUtils.h>
#include <Async/ParallelFor.h>

namespace UE::Mutable::Private::ParallelExecutionUtils
{
	void InvokeBatchParallelFor(int32 Num, TFunctionRef<void(int32)> Body)
	{
		if (Num == 1)
		{
			Body(0);
		}
		else if (Num > 1)
		{
			ParallelFor(Num, Body);
		}
	}

	void InvokeBatchParallelForUnbalanced(int32 Num, TFunctionRef<void(int32)> Body)
	{
		if (Num == 1)
		{
			Body(0);
		}
		else if (Num > 1)
		{
			ParallelFor(Num, Body, EParallelForFlags::Unbalanced);
		}
	}

	void InvokeBatchParallelForSingleThread(int32 Num, TFunctionRef<void(int32)> Body)
	{
		for (int32 BatchId = 0; BatchId < Num; ++BatchId)
		{
			Body(BatchId);
		}
	}
}
