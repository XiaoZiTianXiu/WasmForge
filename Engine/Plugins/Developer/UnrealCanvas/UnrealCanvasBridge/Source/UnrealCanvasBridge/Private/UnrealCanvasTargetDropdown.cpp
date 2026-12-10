// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasTargetDropdown.h"

#include "UnrealCanvasProjectScanner.h"

#include "PropertyHandle.h"
#include "Widgets/Text/STextBlock.h"

TSharedPtr<FString> UnrealCanvasTargetDropdown::BuildOptions(const FString& SentinelLabel, const FString& CurrentValue, TArray<TSharedPtr<FString>>& OutOptions)
{
	OutOptions.Reset();
	OutOptions.Add(MakeShared<FString>(SentinelLabel));
	for (const FUnrealCanvasProjectTargetInfo& Target : UnrealCanvasProjectScanner::ScanTargets())
	{
		OutOptions.Add(MakeShared<FString>(Target.FolderName));
	}

	// Pre-select the configured value so the dropdown highlights it when
	// opened; fall back to the sentinel for empty or stale values.
	TSharedPtr<FString> InitiallySelected = OutOptions[0];
	for (const TSharedPtr<FString>& Option : OutOptions)
	{
		if (*Option == CurrentValue)
		{
			InitiallySelected = Option;
			break;
		}
	}
	return InitiallySelected;
}

TSharedRef<SWidget> UnrealCanvasTargetDropdown::Make(
	TArray<TSharedPtr<FString>>* Options,
	TSharedPtr<FString> InitiallySelected,
	TSharedPtr<IPropertyHandle> PropertyHandle,
	const FString& SentinelLabel,
	TFunction<FString()> GetCurrentValue,
	TSharedPtr<SComboBox<TSharedPtr<FString>>>* OutCombo)
{
	// Lambdas capture SentinelLabel / GetCurrentValue by value so they stay
	// valid for the widget's lifetime regardless of the caller's scope.
	return SAssignNew(*OutCombo, SComboBox<TSharedPtr<FString>>)
		.OptionsSource(Options)
		.InitiallySelectedItem(InitiallySelected)
		.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
		{
			return SNew(STextBlock).Text(FText::FromString(*Item));
		})
		.OnSelectionChanged_Lambda([PropertyHandle, SentinelLabel](TSharedPtr<FString> Item, ESelectInfo::Type)
		{
			if (Item.IsValid() && PropertyHandle.IsValid())
			{
				// SetValue routes through PostEditChangeProperty → RestartServer.
				PropertyHandle->SetValue(*Item == SentinelLabel ? FString() : *Item);
			}
		})
		[
			SNew(STextBlock).Text_Lambda([SentinelLabel, GetCurrentValue]()
			{
				const FString Current = GetCurrentValue();
				return FText::FromString(Current.IsEmpty() ? SentinelLabel : Current);
			})
		];
}
