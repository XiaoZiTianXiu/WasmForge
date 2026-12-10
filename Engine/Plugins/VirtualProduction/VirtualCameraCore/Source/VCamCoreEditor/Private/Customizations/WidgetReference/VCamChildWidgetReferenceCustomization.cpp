// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VCamChildWidgetReferenceCustomization.h"

#include "Algo/RemoveIf.h"
#include "Blueprint/UserWidget.h"
#include "UI/VCamWidget.h"

namespace UE::VCamCoreEditor
{
	TSharedRef<IPropertyTypeCustomization> FVCamChildWidgetReferenceCustomization::MakeInstance()
	{
		return MakeShared<FVCamChildWidgetReferenceCustomization>();
	}

	TArray<UWidget*> FVCamChildWidgetReferenceCustomization::GetSelectableChildWidgets(TWeakObjectPtr<UUserWidget> Widget) const
	{
		TArray<UWidget*> Widgets = FChildWidgetReferenceCustomization::GetSelectableChildWidgets(Widget);
		Widgets.SetNum(Algo::RemoveIf(Widgets, [](UWidget* Widget){ return Cast<UVCamWidget>(Widget) == nullptr; }));
		return Widgets;
	}
}
