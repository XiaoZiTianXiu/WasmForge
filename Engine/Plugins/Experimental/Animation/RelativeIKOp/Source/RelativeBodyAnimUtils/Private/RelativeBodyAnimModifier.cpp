// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RelativeBodyAnimModifier.h"
#include "RelativePropsAnimModifier.h"
#include "RelativeBodyBakeUtils.h"

#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "RelativeBodyAnimNotifies.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/PhysicsAsset.h"

#define LOCTEXT_NAMESPACE "RelativeBodyAnimModifier"

void URelativeBodyAnimModifier::OnApply_Implementation(UAnimSequence* InAnimation)
{
	if (!InAnimation)
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativeBodyAnimNotify. Reason: Invalid Animation");
		return;
	}
	if (!SkeletalMeshAsset)
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativeBodyAnimNotify. Reason: Invalid SkeletalMeshComponent");
		return;
	}
	if (!NotifyClass || NotifyClass == URelativeBodyAnimNotifyBase::StaticClass())
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativeBodyAnimNotify. Reason: Must specify valid relative body notify subclass to create");
		return;
	}
	if (!PhysicsAssetOverride)
	{
		UE_LOGF(LogAnimation, Warning, "RelativeBodyAnimModifier: No physics asset override specified, using skeletal mesh physics asset!");
	}

	UPhysicsAsset* PhysicsAsset = GetPhysicsAsset();
	if (!PhysicsAsset)
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativeBodyAnimNotify. Reason: Must specify valid physics asset");
		return;
	}

	// TODO: Fix floor constraints to bake on body verts too
	FBakeData BakeData;
	FRelativeBodyBakeUtils::BuildBakeData(BakeData, SkeletalMeshAsset, PhysicsAsset, InAnimation, DomainBodyNames, ContactBodyNames, {}, false);

	FBakeSampleData SampleData;
	FRelativeBodyBakeUtils::SampleFramePairVerts(SampleData, BakeData, SampleRate, ContactThreshold);

	FName TrackName("RelBody-<" + SkeletalMeshAsset->GetName() + ">");
	if (!UAnimationBlueprintLibrary::IsValidAnimNotifyTrackName(InAnimation, TrackName))
	{
		UAnimationBlueprintLibrary::AddAnimationNotifyTrack(InAnimation, TrackName, FLinearColor::MakeRandomColor());
		GeneratedNotifyTracks.Add(TrackName);
	}
	if (URelativeBodyBakeAnimNotify* Notify = Cast<URelativeBodyBakeAnimNotify>(
		UAnimationBlueprintLibrary::AddAnimationNotifyEvent(InAnimation, TrackName, 0., NotifyClass)))
	{
		FRelativeBodyBakeUtils::WriteBodyNotify(Notify, BakeData, SampleData);
	}
}

void URelativeBodyAnimModifier::OnRevert_Implementation(UAnimSequence* InAnimation)
{
	for (const FName& TrackName : GeneratedNotifyTracks)
		UAnimationBlueprintLibrary::RemoveAnimationNotifyTrack(InAnimation, TrackName);
	GeneratedNotifyTracks.Reset();
}

UPhysicsAsset* URelativeBodyAnimModifier::GetPhysicsAsset() const
{
	if (PhysicsAssetOverride)
		return PhysicsAssetOverride;
	if (SkeletalMeshAsset)
		return SkeletalMeshAsset->GetPhysicsAsset();
	return nullptr;
}


#undef LOCTEXT_NAMESPACE
