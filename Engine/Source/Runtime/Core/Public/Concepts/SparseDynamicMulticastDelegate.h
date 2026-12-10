// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/CompleteType.h"
#include "Concepts/DerivedFrom.h"

template <typename MulticastDelegate, typename OwningClass, typename DelegateInfoClass>
struct TSparseDynamicDelegate;

namespace UE::Private::SparseDynamicMulticastDelegate
{
	template <typename MulticastDelegate, typename OwningClass, typename DelegateInfoClass>
	void Resolve(const volatile TSparseDynamicDelegate<MulticastDelegate, OwningClass, DelegateInfoClass>*);

	void Resolve(...) = delete;
}

namespace UE
{
	/**
	 * Concept which describes a sparse dynamic multicast delegate.
	 */
	template <typename T>
	concept CSparseDynamicMulticastDelegate = UE::CCompleteType<T> &&
		requires (T* Ptr)
		{
			UE::Private::SparseDynamicMulticastDelegate::Resolve(Ptr);
		};
}
