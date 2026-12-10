// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WidgetPreviewFactory.h"

#include "WidgetPreview.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WidgetPreviewFactory)

UWidgetPreviewFactory::UWidgetPreviewFactory()
{
	SupportedClass = UWidgetPreview::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UWidgetPreviewFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	check(InClass == UWidgetPreview::StaticClass());

	UWidgetPreview* WidgetPreviewAsset = NewObject<UWidgetPreview>(InParent, InName, Flags);
	
	return WidgetPreviewAsset;
}
