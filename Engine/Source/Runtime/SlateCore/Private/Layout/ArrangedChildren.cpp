// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layout/ArrangedChildren.h"
#include "Widgets/SWidget.h"


/* FArrangedChildren interface
 *****************************************************************************/

void FArrangedChildren::AddWidget(const FArrangedWidget& InWidgetGeometry)
{
	AddWidget(InWidgetGeometry.Widget->GetVisibility(), InWidgetGeometry);
}

void FArrangedChildren::InsertWidget(const FArrangedWidget& InWidgetGeometry, int32 Index)
{
	InsertWidget(InWidgetGeometry.Widget->GetVisibility(), InWidgetGeometry, Index);
}