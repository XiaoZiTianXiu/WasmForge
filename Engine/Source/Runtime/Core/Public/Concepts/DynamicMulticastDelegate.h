// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/CompleteType.h"
#include "Concepts/DerivedFrom.h"

template <typename FuncType, typename ThreadSafetyMode>
class TDynamicMulticastDelegate;

namespace UE::Private::DynamicMulticastDelegate
{
	template <typename FuncType, typename ThreadSafetyMode>
	void Resolve(const volatile TDynamicMulticastDelegate<FuncType, ThreadSafetyMode>*);

	void Resolve(...) = delete;
}

namespace UE
{
	/**
	 * Concept which describes a dynamic multicast delegate.
	 */
	template <typename T>
	concept CDynamicMulticastDelegate = UE::CCompleteType<T> &&
		requires (T* Ptr)
		{
			UE::Private::DynamicMulticastDelegate::Resolve(Ptr);
		};
}
