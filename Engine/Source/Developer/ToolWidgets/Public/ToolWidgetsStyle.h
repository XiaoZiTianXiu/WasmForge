// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::ToolWidgets
{
	class FToolWidgetsStyle final
		: public FSlateStyleSet
	{
	public:
		static FName StyleName;

		static TOOLWIDGETS_API FToolWidgetsStyle& Get();

	private:
		FToolWidgetsStyle();
		virtual ~FToolWidgetsStyle() override;
	};
}
