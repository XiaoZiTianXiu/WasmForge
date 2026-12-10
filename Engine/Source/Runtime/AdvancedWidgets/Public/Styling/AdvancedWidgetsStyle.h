// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/PropertyViewer/FieldIconFinder.h"

class ISlateStyle;
class FSlateStyleSet;

namespace UE::AdvancedWidgets
{
/**
 * Style for advanced widgets
 */
class FAdvancedWidgetsStyle
{
public:
	static ADVANCEDWIDGETS_API void Create();
	static ADVANCEDWIDGETS_API void Destroy();
	static ADVANCEDWIDGETS_API const ISlateStyle& Get();

	static const ::UE::PropertyViewer::FFieldColorSettings& GetColorSettings()
	{
		return ColorSettings;
	}

private:
	/** Singleton instances of this style. */
	static ADVANCEDWIDGETS_API TUniquePtr<FSlateStyleSet> Instance;

	/**  */
	static ::UE::PropertyViewer::FFieldColorSettings ColorSettings;
};

} // namespace
