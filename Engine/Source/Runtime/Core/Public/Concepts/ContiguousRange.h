// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// **

#pragma once

#include "Concepts/CompleteType.h"
#include "Traits/IsContiguousContainer.h"
#include <type_traits>

namespace UE
{
	/**
	 * Concept which describes a contiguous range of elements.
	 */
	template <typename T>
	concept CContiguousRange =
		!std::is_reference_v<T> && // TIsContiguousContainer wrongly identifies references to containers as containers
		UE::CCompleteType<T> &&
		TIsContiguousContainer_V<T>;

	/**
	 * Concept which describes a contiguous range of elements or a reference to such a range.
	 */
	template <typename T>
	concept CContiguousRangeOrRef = CContiguousRange<std::remove_reference_t<T>>;
}
