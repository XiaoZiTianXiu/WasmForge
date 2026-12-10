// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layout/ArrangedWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWidget.h"

// Use function to initialize because SNullWidget::NullWidget is not statically initialized yet
const FArrangedWidget& FArrangedWidget::GetNullWidget()
{
	static FArrangedWidget NullArrangedWidget(SNullWidget::NullWidget, FGeometry());
	checkSlow(&SNullWidget::NullWidget.Get() != nullptr);
	return NullArrangedWidget;
}

FString FArrangedWidget::ToString( ) const
{
	return FString::Printf(TEXT("%s @ %s"), *Widget->ToString(), *Geometry.ToString());
}


FWidgetAndPointer::FWidgetAndPointer()
	: FArrangedWidget(FArrangedWidget::GetNullWidget())
{}

FWidgetAndPointer::FWidgetAndPointer(const FArrangedWidget& InWidget)
	: FArrangedWidget(InWidget)
	, OptionalPointerPosition()
{}

FWidgetAndPointer::FWidgetAndPointer(const FArrangedWidget& InWidget, TOptional<FVirtualPointerPosition> InPosition)
	: FArrangedWidget(InWidget)
	, OptionalPointerPosition(InPosition)
{}
