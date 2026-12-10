// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/IBlueprintWidgetCustomizationExtender.h"
#include "Blueprint/UserWidget.h"
#include "UObject/WeakObjectPtr.h"

class SWidget;
class IDetailsView;

class FUIComponentCustomizationExtender : public IBlueprintWidgetCustomizationExtender
{
public:
	static TSharedPtr<FUIComponentCustomizationExtender> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailLayout, const TArrayView<UWidget*> InWidgets, const TSharedRef<FWidgetBlueprintEditor>& InWidgetBlueprintEditor) override;

private:

	void CustomizeComponentPropertyTypes(TSharedPtr<IDetailsView> InDetailView);

	/** The selected widget in the details panel. */
	TWeakObjectPtr<class UWidget> Widget;
	TWeakPtr<FWidgetBlueprintEditor> WidgetBlueprintEditor;
	TArray<TWeakPtr<IDetailsView>> UpdateQueuedForDetailsView;
};
