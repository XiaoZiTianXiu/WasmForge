// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * This class is used to defer the execution of object methods that would otherwise be executing at an unsafe point, due to concurrent processing.
 */
class FNiagaraDeferredMethodQueue
{
public:
	DECLARE_DELEGATE(FMethod);

	void Enqueue(const FMethod& Func)
	{
		Queue.Add(Func);
	}

	void Enqueue(FMethod&& Func)
	{
		Queue.Add(MoveTemp(Func));
	}

	void ExecuteAndClear()
	{
		for (auto& Method : Queue)
		{
			Method.ExecuteIfBound();
		}
		Queue.Reset();
	}

private:
	TArray<FMethod> Queue;
};
