// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Retargeter/RetargetOps/FilterBoneOp.h"

#include "Kismet/KismetSystemLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FilterBoneOp)

#define LOCTEXT_NAMESPACE "FilterBoneOp"


const UClass* FIKRetargetFilterBoneOpSettings::GetControllerType() const
{
	return UIKRetargetFilterBoneController::StaticClass();
}

void FIKRetargetFilterBoneOpSettings::CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom)
{
	// copies everything except the bones we are operating on (those require reinit)
	const TArray<FName> PropertiesToIgnore = {GET_MEMBER_NAME_CHECKED(FIKRetargetFilterBoneOpSettings, BonesToFilter)};
	FIKRetargetOpBase::CopyStructProperties(
		FIKRetargetFilterBoneOpSettings::StaticStruct(),
		InSettingsToCopyFrom,
		this,
		PropertiesToIgnore);
}

bool FIKRetargetFilterBoneOp::Initialize(
	const FIKRetargetProcessor& Processor,
	const FRetargetSkeleton& SourceSkeleton,
	const FTargetSkeleton& TargetSkeleton,
	const FIKRetargetOpBase* InParentOp, FIKRigLogger& Log)
{
	bIsInitialized = false;
	
	for (FFilterBoneData& FilterBoneData : Settings.BonesToFilter)
	{
		// find the target bone
		FilterBoneData.TargetBone.BoneIndex = TargetSkeleton.FindBoneIndexByName(FilterBoneData.TargetBone.BoneName);
		FilterBoneData.bIsReady = FilterBoneData.TargetBone.BoneIndex != INDEX_NONE;
		if (!FilterBoneData.bIsReady)
		{
			Log.LogWarning(FText::Format(
				LOCTEXT("MissingSourceBone", "Filter Bone op refers to non-existant target bone, {0}."),
				FText::FromName(FilterBoneData.TargetBone.BoneName)));
		}
	}
	
	// always treat this op as "initialized", individual filters will only execute if their prerequisites are met
	bIsInitialized = true;
	// force to initialize bone rotations on next update
	bResetPlayback = true;
	return true;
}

void FIKRetargetFilterBoneOp::Run(
	FIKRetargetProcessor& Processor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
	// true on the first run or if playback was reset or reversed
	if (bResetPlayback)
	{
		// do not filter on first run, just reset prev rotations
		ResetFilters(OutTargetGlobalPose);
		bResetPlayback = false;
	}

	const FRetargetSkeleton& TargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
	for (FFilterBoneData& FilterBoneData : Settings.BonesToFilter)
	{
		if (!FilterBoneData.bIsReady)
		{
			continue;
		}

		FTransform TargetGlobalTransform = OutTargetGlobalPose[FilterBoneData.TargetBone.BoneIndex];
		const FQuat FilteredRotation = FilterBoneData.Filter.Update(TargetGlobalTransform.GetRotation(), InDeltaTime, Settings.FilterSettings);
		const FQuat FinalRotation = FQuat::FastLerp(TargetGlobalTransform.GetRotation(), FilteredRotation, Settings.Alpha).GetNormalized();
		TargetGlobalTransform.SetRotation(FinalRotation);

		// assign result and update children
		TargetSkeleton.SetGlobalTransformAndUpdateChildren(FilterBoneData.TargetBone.BoneIndex, TargetGlobalTransform,OutTargetGlobalPose);
	}
}

const UScriptStruct* FIKRetargetFilterBoneOp::GetSettingsType() const
{
	return FIKRetargetFilterBoneOpSettings::StaticStruct();
}

const UScriptStruct* FIKRetargetFilterBoneOp::GetType() const
{
	return FIKRetargetFilterBoneOp::StaticStruct();
}

void FIKRetargetFilterBoneOp::OnPlaybackReset()
{
	if (Settings.bResetPlayback)
	{
		bResetPlayback = true;	
	}
}

void FIKRetargetFilterBoneOp::ResetFilters(TArray<FTransform>& OutTargetGlobalPose)
{
	for (FFilterBoneData& FilterBoneData : Settings.BonesToFilter)
	{
		if (!FilterBoneData.bIsReady)
		{
			continue;
		}

		FilterBoneData.Filter.Reset();
	}
}

FIKRetargetOpSettingsBase* FIKRetargetFilterBoneOp::GetSettings()
{
	return &Settings;
}

// BEGIN CONTROLLER

FIKRetargetFilterBoneOpSettings UIKRetargetFilterBoneController::GetSettings()
{
	if (!HasOpSettings(TEXT("GetSettings")))
	{
		return {};
	}
	return *reinterpret_cast<FIKRetargetFilterBoneOpSettings*>(OpSettingsToControl);
}

void UIKRetargetFilterBoneController::SetSettings(FIKRetargetFilterBoneOpSettings InSettings)
{
	if (!HasOpSettings(TEXT("SetSettings")))
	{
		return;
	}
	ApplySettings(TEXT("SetSettings"), FIKRetargetFilterBoneOpSettings::StaticStruct(), InSettings);
}

void UIKRetargetFilterBoneController::ClearBonesToFilter()
{
	if (!HasOpSettings(TEXT("ClearBonesToFilter")))
	{
		return;
	}
	ModifyOwningRetargeter();
	FIKRetargetFilterBoneOpSettings* Settings = reinterpret_cast<FIKRetargetFilterBoneOpSettings*>(OpSettingsToControl);
	Settings->BonesToFilter.Reset();
}

void UIKRetargetFilterBoneController::AddBoneToFilter(const FName InTargetBone)
{
	if (!HasOpSettings(TEXT("AddBoneToFilter")))
	{
		return;
	}
	FIKRetargetFilterBoneOpSettings* Settings = reinterpret_cast<FIKRetargetFilterBoneOpSettings*>(OpSettingsToControl);

	// skip if bone already present
	for (FFilterBoneData& BonePair : Settings->BonesToFilter)
	{
		if (BonePair.TargetBone == InTargetBone)
		{
			return;
		}
	}

	// add new bone
	ModifyOwningRetargeter();
	FFilterBoneData NewBonePair;
	NewBonePair.TargetBone.BoneName = InTargetBone;
	Settings->BonesToFilter.Add(NewBonePair);
}

void UIKRetargetFilterBoneController::RemoveBoneToFilter(const FName InTargetBone)
{
	if (!HasOpSettings(TEXT("RemoveBoneToFilter")))
	{
		return;
	}
	FIKRetargetFilterBoneOpSettings* Settings = reinterpret_cast<FIKRetargetFilterBoneOpSettings*>(OpSettingsToControl);
	const int32 BoneIndex = Settings->BonesToFilter.IndexOfByPredicate([&InTargetBone](const FFilterBoneData& BoneToFilter) { return BoneToFilter.TargetBone.BoneName == InTargetBone; });
	if (BoneIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("RemoveBoneToFilter: Bone is not being filtered: %s."), *InTargetBone.ToString()));
		return;
	}
	ModifyOwningRetargeter();
	Settings->BonesToFilter.RemoveAt(BoneIndex);
}

TArray<FName> UIKRetargetFilterBoneController::GetAllBonesToFilter()
{
	if (!HasOpSettings(TEXT("GetAllBonesToFilter")))
	{
		return {};
	}
	TArray<FName> AllBonesToFilter;
	
	FIKRetargetFilterBoneOpSettings* Settings = reinterpret_cast<FIKRetargetFilterBoneOpSettings*>(OpSettingsToControl);
	for (FFilterBoneData& BoneToFilter : Settings->BonesToFilter)
	{
		AllBonesToFilter.Add(BoneToFilter.TargetBone.BoneName);
	}
	
	return MoveTemp(AllBonesToFilter);
}


#undef LOCTEXT_NAMESPACE

