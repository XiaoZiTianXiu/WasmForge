// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateStyle.h"

namespace WorldBrowser
{
	class FWorldBrowserStyle final : public FSlateStyleSet
	{
	public:

		FWorldBrowserStyle();
		virtual ~FWorldBrowserStyle() { FSlateStyleRegistry::UnRegisterSlateStyle(*this); }
	
		static FWorldBrowserStyle& Get()
		{
			static FWorldBrowserStyle Inst;
			return Inst;
		}
	};
}

