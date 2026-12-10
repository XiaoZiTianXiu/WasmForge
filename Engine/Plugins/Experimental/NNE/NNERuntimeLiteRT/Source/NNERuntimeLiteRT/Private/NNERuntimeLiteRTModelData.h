// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_NNE_RUNTIME_LITERT

#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"

namespace UE::NNERuntimeLiteRT::Private
{
	class FModelData
	{
	public:
		static constexpr uint32 FormatMagic = uint32('L') | (uint32('R') << 8) | (uint32('T') << 16) | (uint32('0') << 24);
		static constexpr int32 FormatVersion = 1;

		bool Store(TArray64<uint8>& OutData) const;

		bool Load(TConstArrayView64<uint8> Data);

		static bool IsCompatible(TConstArrayView64<uint8> Data);

		// Non-owning view into file data. On saving, copy of file data is written. When loading, points to source passed to Load().
		TConstArrayView64<uint8> FileData;
	};
}

#endif // WITH_NNE_RUNTIME_LITERT
