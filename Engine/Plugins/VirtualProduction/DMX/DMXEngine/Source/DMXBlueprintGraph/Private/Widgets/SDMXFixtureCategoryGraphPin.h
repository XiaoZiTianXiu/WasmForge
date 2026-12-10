// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphPin.h"

#include "CoreMinimal.h"


class SDMXFixtureCategoryGraphPin
	: public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SDMXFixtureCategoryGraphPin)
	{}
	SLATE_END_ARGS()

	/**  Constructs this widet */
	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

	//~ Begin SGraphPin Interface
	virtual TSharedRef<SWidget>	GetDefaultValueWidget() override;
	//~ End SGraphPin Interface

private:
	/** Gets the currently selected value */
	FName GetValue() const;

	/** Sets the currently selected value */
	void SetValue(FName NewValue);
};
