// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <type_traits>

namespace UE
{
	namespace Private::DistinctTypes
	{
		template <typename... Ts>
        inline constexpr std::size_t TNumDuplicates_V = 0;
		
		/** Number of duplicate type pairs in Ts. 0 if every type is distinct */
        template <typename T, typename... OtherTs>
		inline constexpr std::size_t TNumDuplicates_V<T, OtherTs...> = (std::size_t{0} + ... + (std::is_same_v<T, OtherTs> ? 1 : 0)) + TNumDuplicates_V<OtherTs...>;
	}

	/** Concept which is satisfied when every type in the parameter pack is distinct from all the others */
	template <typename... Ts>
	concept CDistinctTypes = (UE::Private::DistinctTypes::TNumDuplicates_V<Ts...> == 0);
}