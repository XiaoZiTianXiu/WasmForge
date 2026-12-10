// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineStyle final : public FSlateStyleSet
	{
	public:
		FAnimGenOfflineStyle();
		virtual ~FAnimGenOfflineStyle() override;

		// Exported so other plugins in the AnimGenOffline family can reuse its icons.
		static ANIMGENOFFLINE_API FAnimGenOfflineStyle& Get();
	};
} // namespace UE::AnimGenOffline
