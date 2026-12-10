// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Widgets/SBoxPanel.h"
#include "Input/Reply.h"
#include "TG_OutputSettings.h"
#include <Widgets/Input/SCheckBox.h>
#include "Widgets/SCompoundWidget.h"

class STG_OutputSelector : public SCompoundWidget
{
	DECLARE_DELEGATE_TwoParams(FOnOutputSelectionChanged, const FString ItemName, ECheckBoxState NewState);

	SLATE_BEGIN_ARGS(STG_OutputSelector)
	{}
	SLATE_ARGUMENT(FText, Name)
	SLATE_ARGUMENT(bool, bIsSelected)
	SLATE_ARGUMENT(TSharedPtr<SWidget>, ThumbnailWidget)
	SLATE_EVENT(FOnOutputSelectionChanged, OnOutputSelectionChanged)
	SLATE_END_ARGS()

public:
	void Construct(const FArguments& InArgs);
	ECheckBoxState OnCheckBoxState() const;

	FOnOutputSelectionChanged OnOutputSelectionChanged;
private:
	bool bIsSelected;
};
