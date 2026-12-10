// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGCategoryTypeCustomization.h"
#include "DetailLayoutBuilder.h"

void FSVGCategoryTypeCustomization::CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	// We want the SVG category before the Rendering one
	InDetailBuilder.EditCategory(TEXT("SVG"), FText::GetEmpty(), ECategoryPriority::TypeSpecific);
}
