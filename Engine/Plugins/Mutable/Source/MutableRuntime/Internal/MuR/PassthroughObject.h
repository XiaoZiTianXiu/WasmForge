// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/TVariant.h"
#include "MuR/Serialisation.h"

#include "Tasks/Task.h"
#include "Templates/Casts.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"


namespace UE::Mutable::Private
{
	using PASSTHROUGH_ID = uint32;
	static_assert(sizeof(PASSTHROUGH_ID) == 4); // Passthrough object Ids are stored in the program as uint32

	constexpr PASSTHROUGH_ID PASSTHROUGH_ID_INVALID = TNumericLimits<PASSTHROUGH_ID>::Max();

	MUTABLERUNTIME_API PASSTHROUGH_ID GetPassthroughId(const TSoftObjectPtr<UObject>& SoftObjectPtr);

	/** Return the loaded object, or an empty pointer if the load failed or the future is invalid (passthrough object not set,
	 * or created without a resource provider at compile time). Blocks if the load is not completed yet; to avoid
	 * that, wait for the EndEvents returned alongside the FSystem Get results before consuming them.
	 * The returned strong pointer keeps the object alive even if the task (and its result) is released.
	 * Taken by value because GetResult is non-const. */
	template<typename T>
	TStrongObjectPtr<T> GetPassthroughObject(UE::Tasks::TTask<TStrongObjectPtr<T>> Task)
	{
		return Task.IsValid() ? Task.GetResult() : TStrongObjectPtr<T>();
	}

	/** Like GetPassthroughObject but never blocks: returns an empty pointer if the load is not completed yet. */
	template<typename T>
	TStrongObjectPtr<T> GetPassthroughObjectIfCompleted(UE::Tasks::TTask<TStrongObjectPtr<T>> Task)
	{
		return Task.IsValid() && Task.IsCompleted() ? Task.GetResult() : TStrongObjectPtr<T>();
	}
}
