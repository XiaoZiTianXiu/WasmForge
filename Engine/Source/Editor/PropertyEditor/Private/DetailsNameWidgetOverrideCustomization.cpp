// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailsNameWidgetOverrideCustomization.h"
#include "PropertyPath.h"
#include "Widgets/SWidget.h"

FDetailsNameWidgetOverrideCustomization::FDetailsNameWidgetOverrideCustomization()
{
}

TSharedRef<SWidget> FDetailsNameWidgetOverrideCustomization::CustomizeName(TSharedRef<SWidget> InnerNameContent, FPropertyPath& Path)
{
	return InnerNameContent;
}
