// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::ImageWidgets
{
	/**
	 * Style declarations for the image widgets.
	 */
	class FImageWidgetsStyle : public FSlateStyleSet
	{
	public:
		static FName StyleName;

		static FImageWidgetsStyle& Get();

	private:
		FImageWidgetsStyle();
		virtual ~FImageWidgetsStyle() override;
	};
}
