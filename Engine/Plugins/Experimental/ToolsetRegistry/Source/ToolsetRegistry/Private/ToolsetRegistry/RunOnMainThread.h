// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

#include "Async/Async.h"
#include "Async/Future.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ToolsetRegistry::Internal
{
	// Run a function on the main thread as soon as possible.
	template<typename CallableT>
	inline auto RunOnMainThread(CallableT&& Callable) -> 
		TFuture<decltype(Forward<CallableT>(Callable)())>
	{
		if (IsInGameThread())
		{
			using ReturnT = decltype(Forward<CallableT>(Callable)());
			if constexpr (std::is_void_v<ReturnT>)
			{
				Callable();
				return MakeFulfilledPromise<void>().GetFuture();
			}
			else
			{
				return MakeFulfilledPromise<ReturnT>(Callable()).GetFuture();
			}
		}
		else
		{
			return Async(EAsyncExecution::TaskGraphMainThread, Forward<CallableT>(Callable));
		}
	}
}