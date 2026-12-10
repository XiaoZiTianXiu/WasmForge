// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"


enum class ECustomTimeStepSynchronizationState;

class STimedDataMonitorPanel;
enum class ECheckBoxState : uint8;

class STimedDataGenlock : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STimedDataGenlock) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<STimedDataMonitorPanel> OwnerPanel);

	void RequestRefresh();
	void UpdateCachedValue(float InDeltaTime);

private:
	FText GetStateText() const;
	FSlateColor GetStateColorAndOpacity() const;
	FText GetCustomTimeStepText() const;

	bool IsCustomTimeStepEnabled() const;
	float GetFPSFraction() const;

	FText GetFPSText() const  { return CachedFPSText; }
	FText GetDeltaTimeText() const  { return CachedDeltaTimeText; }
	FText GetIdleTimeText() const  { return CachedIdleTimeText; }

	void ShowCustomTimeStepSetting(ECheckBoxState);
	void ReinitializeCustomTimeStep(ECheckBoxState);

private:
	TWeakPtr<STimedDataMonitorPanel> OwnerPanel;

	ECustomTimeStepSynchronizationState CachedState;
	FText CachedCustomTimeStepText;
	FText CachedFPSText;
	FText CachedDeltaTimeText;
	FText CachedIdleTimeText;
};
