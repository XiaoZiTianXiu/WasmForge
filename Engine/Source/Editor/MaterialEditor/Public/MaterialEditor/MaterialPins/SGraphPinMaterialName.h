// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SGraphPin.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

#define UE_API MATERIALEDITOR_API

class SSearchableComboBox;
class UEdGraphPin;

/**
 * Graph pin widget for FName properties that have a GetOptions UFUNCTION.
 * Renders as a searchable combo box populated with the options returned by the GetOptions function on the owning material expression.
 */
class SGraphPinMaterialName : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SGraphPinMaterialName) {}
		SLATE_ARGUMENT(TArray<TSharedPtr<FString>>, OptionsList)
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

protected:
	UE_API virtual TSharedRef<SWidget> GetDefaultValueWidget() override;

private:
	FText GetTypeInValue() const;
	void HandleSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo);
	TSharedRef<SWidget> GenerateComboBoxEntry(TSharedPtr<FString> Value);

	TArray<TSharedPtr<FString>> OptionsList;
	TSharedPtr<SSearchableComboBox> ComboBox;
};

#undef UE_API
