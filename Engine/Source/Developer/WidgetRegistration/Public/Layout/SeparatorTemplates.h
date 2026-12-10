// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "SeparatorBuilder.h"


/**
 * A struct which holds methods that provide templates for FSeparatorBuilders. The provided FSeparatorBuilders
 * can be updated as needed with the FSeparatorBuilder API.
 */
struct FSeparatorTemplates
{
	/**
	* Creates and returns a small (2 Slate Unit), vertical FSeparatorBuilder with the color of the theme
	 * specified color for Background
	 *
	 * @return a small (2 Slate Unit), vertical FSeparatorBuilder with the color of the theme
	 * specified color for Background
	 */
	WIDGETREGISTRATION_API static FSeparatorBuilder SmallVerticalBackgroundNoBorder();

	/**
	* Creates and returns a small (2 Slate Unit), horizontal FSeparatorBuilder set to the color of the theme
	* specified color for Background
	*
	* @return a small (2 Slate Unit), horizontal FSeparatorBuilder with the color of the theme
	* specified color for Background
	 */
	WIDGETREGISTRATION_API static FSeparatorBuilder SmallHorizontalBackgroundNoBorder();

	/**
	* Creates and returns a small (2 Slate Unit), horizontal FSeparatorBuilder set to the color of the theme
	 * specified color for Panels.
	 *
	 * @return a small (2 Slate Unit), horizontal FSeparatorBuilder with the color of the theme
	 * specified color for Panels.
	 */
	WIDGETREGISTRATION_API static FSeparatorBuilder SmallHorizontalPanelNoBorder();
};
