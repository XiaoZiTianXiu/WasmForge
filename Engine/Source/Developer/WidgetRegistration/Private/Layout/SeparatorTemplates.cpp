// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layout/SeparatorTemplates.h"

FSeparatorBuilder FSeparatorTemplates::SmallVerticalBackgroundNoBorder()
{
	return FSeparatorBuilder{ EStyleColor::Background, Orient_Vertical };
}

FSeparatorBuilder FSeparatorTemplates::SmallHorizontalBackgroundNoBorder()
{
	return FSeparatorBuilder{};
}

FSeparatorBuilder FSeparatorTemplates::SmallHorizontalPanelNoBorder()
{
	return FSeparatorBuilder{ EStyleColor::Panel };
}
