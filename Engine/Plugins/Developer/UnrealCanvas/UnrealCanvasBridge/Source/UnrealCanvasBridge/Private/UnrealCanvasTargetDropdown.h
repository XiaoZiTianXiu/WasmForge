// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "Widgets/Input/SComboBox.h"

class IPropertyHandle;
class SWidget;

/** Shared builder for the project-target dropdowns in the two UnrealCanvasBridge
 *  settings customizations (project-wide target and per-user override).
 *  Mirrors the FUnrealCanvasVersionDropdown precedent: the caller owns the options
 *  array (SComboBox keeps a raw pointer to it) and the combo handle; this
 *  helper fills the options and builds the widget. */
namespace UnrealCanvasTargetDropdown
{
	/** Fill OutOptions with SentinelLabel + the discovered Config/<SharedFolderName>/
	 *  target folder names, and return the entry matching CurrentValue
	 *  (the sentinel when CurrentValue is empty or stale). */
	TSharedPtr<FString> BuildOptions(const FString& SentinelLabel, const FString& CurrentValue, TArray<TSharedPtr<FString>>& OutOptions);

	/** Build the combo. Selecting SentinelLabel writes an empty string through
	 *  PropertyHandle (routing PostEditChangeProperty → server restart);
	 *  selecting a target writes its folder name. GetCurrentValue feeds the
	 *  closed-combo label. */
	TSharedRef<SWidget> Make(
		TArray<TSharedPtr<FString>>* Options,
		TSharedPtr<FString> InitiallySelected,
		TSharedPtr<IPropertyHandle> PropertyHandle,
		const FString& SentinelLabel,
		TFunction<FString()> GetCurrentValue,
		TSharedPtr<SComboBox<TSharedPtr<FString>>>* OutCombo);
}
