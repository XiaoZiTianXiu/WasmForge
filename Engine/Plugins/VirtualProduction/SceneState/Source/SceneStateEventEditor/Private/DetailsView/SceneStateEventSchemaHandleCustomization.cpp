// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateEventSchemaHandleCustomization.h"
#include "DetailWidgetRow.h"
#include "Widgets/SSceneStateEventSchemaPicker.h"

namespace UE::SceneState::Editor
{

void FEventSchemaHandleCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InStructPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	InHeaderRow
		.NameContent()
		[
			InStructPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(SEventSchemaPicker, InStructPropertyHandle)
		];
}

} // UE::SceneState::Editor
