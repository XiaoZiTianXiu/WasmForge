// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UserInterface/Widgets/PropertyUpdatedWidgetBuilder.h"

FPropertyUpdatedWidgetBuilder::FPropertyUpdatedWidgetBuilder() : FToolElementRegistrationArgs("FPropertyUpdatedWidget")
{
}

FPropertyUpdatedWidgetBuilder& FPropertyUpdatedWidgetBuilder::Bind_IsVisible(TAttribute<EVisibility> InIsVisible)
{
	IsVisible = InIsVisible;
	return *this;
}

FPropertyUpdatedWidgetBuilder& FPropertyUpdatedWidgetBuilder::Set_ResetToDefault(FResetToDefault InResetToDefault)
{
	ResetToDefault.Unbind();
	ResetToDefault = InResetToDefault;
	return *this;
}

FPropertyUpdatedWidgetBuilder::FResetToDefault FPropertyUpdatedWidgetBuilder::Get_ResetToDefault()
{
	return ResetToDefault;
}

void FPropertyUpdatedWidgetBuilder::Bind_IsRowHovered(TAttribute<bool> InIsRowHoveredAttr)
{
	IsRowHoveredAttr = InIsRowHoveredAttr;
}
