// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphPin.h"
#include "GameplayTagContainer.h"

class SComboButton;

class SGameplayTagQueryGraphPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SGameplayTagQueryGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

	//~ Begin SGraphPin Interface
	virtual TSharedRef<SWidget>	GetDefaultValueWidget() override;
	//~ End SGraphPin Interface

private:
	/** Parses the Data from the pin to fill in the names of the array. */
	void ParseDefaultValueData();

	FGameplayTagQuery GetTagQuery() const;
	void OnTagQueryChanged(const FGameplayTagQuery& NewTagQuery);

	/** Parse tag query used for editing. */
	FGameplayTagQuery TagQuery;
};
