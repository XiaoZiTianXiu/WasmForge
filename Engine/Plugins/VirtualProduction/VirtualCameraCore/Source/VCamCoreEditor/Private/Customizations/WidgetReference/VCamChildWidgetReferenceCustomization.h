// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChildWidgetReferenceCustomization.h"

class UUserWidget;

namespace UE::VCamCoreEditor
{
	class FVCamChildWidgetReferenceCustomization : public FChildWidgetReferenceCustomization
	{
	public:
		
		static TSharedRef<IPropertyTypeCustomization> MakeInstance();
		
	protected:
		
		//~ Begin FWidgetReferenceForBlueprintCustomization Interface
		virtual TArray<UWidget*> GetSelectableChildWidgets(TWeakObjectPtr<UUserWidget> Widget) const override;
		//~ End FWidgetReferenceForBlueprintCustomization Interface
	};
}


