// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboButton.h"

//////////////////////////////////////////////////////////////////////
class AActor;

DECLARE_DELEGATE_OneParam(FOnPivotActorPicked, AActor*)

class SLevelInstancePivotPicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLevelInstancePivotPicker) {}
		SLATE_EVENT(FOnPivotActorPicked, OnPivotActorPicked)
	SLATE_END_ARGS()

public:
	void Construct(const FArguments& InArgs);

private:
	FText GetSelectedPivotActorText() const;
	void OnPivotActorPicked(AActor* PickedActor);

	FOnPivotActorPicked OnPivotActorPickedEvent;
	TWeakObjectPtr<AActor> PivotActor;
	TSharedPtr<SComboButton> PivotActorPicker;
};