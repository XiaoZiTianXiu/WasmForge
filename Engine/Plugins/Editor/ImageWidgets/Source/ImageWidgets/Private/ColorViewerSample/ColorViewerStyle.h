// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if IMAGE_WIDGETS_BUILD_COLOR_VIEWER_SAMPLE

#include "Styling/SlateStyle.h"

namespace UE::ImageWidgets::Sample
{
	/**
	 * Style declarations for the color viewer sample.
	 */
	class FColorViewerStyle : public FSlateStyleSet
	{
	public:
		static FName StyleName;

		static FColorViewerStyle& Get();

	private:
		FColorViewerStyle();
		virtual ~FColorViewerStyle() override;
	};
}

#endif // IMAGE_WIDGETS_BUILD_COLOR_VIEWER_SAMPLE