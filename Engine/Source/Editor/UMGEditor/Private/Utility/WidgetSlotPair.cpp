// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Utility/WidgetSlotPair.h"
#include "Components/PanelSlot.h"
#include "WidgetBlueprintEditorUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WidgetSlotPair)

UWidgetSlotPair::UWidgetSlotPair()
{
}

void UWidgetSlotPair::SetWidgetName(FName InWidgetName)
{
	WidgetName = InWidgetName;
}

void UWidgetSlotPair::SetWidget(UWidget* InWidget)
{
	WidgetName = InWidget->GetFName();

	TMap<FName, FString> ExportedSlotProperties;
	FWidgetBlueprintEditorUtils::ExportPropertiesToText(InWidget->Slot, ExportedSlotProperties);

	for ( const auto& Entry : ExportedSlotProperties )
	{
		SlotPropertyNames.Add(Entry.Key);
		SlotPropertyValues.Add(Entry.Value);
	}
}

FName UWidgetSlotPair::GetWidgetName() const
{
	return WidgetName;
}

void UWidgetSlotPair::GetSlotProperties(TMap<FName, FString>& OutSlotProperties) const
{
	checkSlow(SlotPropertyNames.Num() == SlotPropertyValues.Num());

	for ( int32 PropertyIndex = 0; PropertyIndex < SlotPropertyNames.Num(); PropertyIndex++ )
	{
		OutSlotProperties.Add(SlotPropertyNames[PropertyIndex], SlotPropertyValues[PropertyIndex]);
	}
}
