// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::NNEDenoiser::Private
{
	
	struct FParameters
	{
		struct FTilingConfig
		{
			int32 Alignment = 1;
			int32 Overlap{};
			int32 MaxSize{};
			int32 MinSize = 1;
		};

		FTilingConfig TilingConfig{};
	};

} // namespace UE::NNEDenoiser::Private