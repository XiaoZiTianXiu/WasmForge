// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <type_traits>

#include "MetasoundNodeInterface.h"
#include "Templates/SharedPointer.h"

namespace Metasound
{
	/** Determines whether the constructor provided by the node is usable in node
	 * registration. */
	template<typename T>
	struct TIsNodeConstructorSupported
	{
	private:
		static constexpr bool bIsConstructibleWithFNodeData = std::is_constructible_v<T, ::Metasound::FNodeData>;
		static constexpr bool bIsConstructibleWithFNodeDataAndClassMetadata = std::is_constructible_v<T, ::Metasound::FNodeData, TSharedRef<const FNodeClassMetadata>>;

	public:
		static constexpr bool Value = bIsConstructibleWithFNodeData || bIsConstructibleWithFNodeDataAndClassMetadata;
	};
}

