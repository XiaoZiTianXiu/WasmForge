// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Animation/AnimBlueprint.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboBox.h"

class UAnimBlueprint;
class UPoseWatchPoseElement;

class SPoseWatchPicker : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SPoseWatchPicker) : _AnimBlueprintGeneratedClass(nullptr) {}
		SLATE_ATTRIBUTE(const UAnimBlueprintGeneratedClass*, AnimBlueprintGeneratedClass)
		SLATE_ARGUMENT(FText, DefaultEntryDisplayText)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	UPoseWatchPoseElement* GetCurrentPoseWatch() const;

protected:
	void OnPoseWatchesChanged(UAnimBlueprint* InAnimBlueprint, UEdGraphNode* /*InNode*/);
	void RebuildPoseWatches();

protected:
	TSharedPtr<SComboBox<TSharedPtr<TWeakObjectPtr<UPoseWatchPoseElement>>>> PoseWatchComboBox;
	TArray<TSharedPtr<TWeakObjectPtr<UPoseWatchPoseElement>>> CachedPoseWatches;
	TAttribute<const UAnimBlueprintGeneratedClass*> AnimBlueprintAttribute;
	TWeakObjectPtr<UPoseWatchPoseElement> SelectedPoseWatch = nullptr;
};