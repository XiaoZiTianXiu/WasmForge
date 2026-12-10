// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RelativePropsAnimModifier.h"
#include "RelativeBodyBakeUtils.h"

#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "RelativeBodyAnimNotifies.h"
#include "Rendering/SkeletalMeshRenderData.h"

#define LOCTEXT_NAMESPACE "RelativePropsAnimModifier"

FMeshDescription* FPropsInfo::GetMeshDescription(int32 LodIndex) const
{
	if (PropSkeletalMeshAsset)
	{
		return PropSkeletalMeshAsset->GetMeshDescription(LodIndex);
	}
	
	if (PropStaticMeshAsset)
	{
		return PropStaticMeshAsset->GetMeshDescription(LodIndex);
	}
	
	return nullptr;
}

void URelativePropsAnimModifier::OnApply_Implementation(UAnimSequence* InAnimation)
{
	if (!InAnimation)
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativePropsAnimNotify. Reason: Invalid Animation");
		return;
	}
	if (!SkeletalMeshAsset)
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativePropsAnimNotify. Reason: Invalid SkeletalMeshComponent");
		return;
	}
	if (!PropsNotifyClass || PropsNotifyClass == URelativeBodyAnimNotifyBase::StaticClass())
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativePropsAnimNotify. Reason: Must specify valid relative props notify subclass to create");
		return;
	}
	if (!PhysicsAssetOverride)
	{
		UE_LOGF(LogAnimation, Warning, "RelativePropsAnimModifier: No physics asset override specified, using skeletal mesh physics asset!");
	}

	UPhysicsAsset* PhysicsAsset = GetPhysicsAsset();
	if (!PhysicsAsset)
	{
		UE_LOGF(LogAnimation, Error, "Cannot create RelativePropsAnimNotify. Reason: Must specify valid physics asset");
		return;
	}

	FBakeData BakeData;
	FRelativeBodyBakeUtils::BuildBakeData(BakeData, SkeletalMeshAsset, PhysicsAsset, InAnimation, DomainBodyNames, ContactBodyNames, PropsData, bPropsFloorInfoBaking);

	// Translator emits nothing if every prop was invalid; bail before sampling.
	if (BakeData.AttributeGraph.Edges.Num() <= BakeData.BodyEdgeCount)
	{
		return;
	}

	FBakeSampleData SampleData;
	FRelativeBodyBakeUtils::SampleFramePairVerts(SampleData, BakeData, SampleRate, ContactThreshold);

	if (NotifyClass && NotifyClass->IsChildOf(URelativeBodyBakeAnimNotify::StaticClass()))
	{
		FName TrackName("RelBody-<" + SkeletalMeshAsset->GetName() + ">");
		if (!UAnimationBlueprintLibrary::IsValidAnimNotifyTrackName(InAnimation, TrackName))
		{
			UAnimationBlueprintLibrary::AddAnimationNotifyTrack(InAnimation, TrackName, FLinearColor::MakeRandomColor());
			GeneratedNotifyTracks.Add(TrackName);
		}
		if (URelativeBodyBakeAnimNotify* BodyNotify = Cast<URelativeBodyBakeAnimNotify>(
			UAnimationBlueprintLibrary::AddAnimationNotifyEvent(InAnimation, TrackName, 0., NotifyClass)))
		{
			FRelativeBodyBakeUtils::WriteBodyNotify(BodyNotify, BakeData, SampleData);
		}
	}

	if (PropsNotifyClass->IsChildOf(URelativePropsBakeAnimNotify::StaticClass()))
	{
		FName TrackName("RelProps-<" + SkeletalMeshAsset->GetName() + ">");
		if (!UAnimationBlueprintLibrary::IsValidAnimNotifyTrackName(InAnimation, TrackName))
		{
			UAnimationBlueprintLibrary::AddAnimationNotifyTrack(InAnimation, TrackName, FLinearColor::MakeRandomColor());
			GeneratedNotifyTracks.Add(TrackName);
		}
		if (URelativePropsBakeAnimNotify* PropsNotify = Cast<URelativePropsBakeAnimNotify>(
			UAnimationBlueprintLibrary::AddAnimationNotifyEvent(InAnimation, TrackName, 0., PropsNotifyClass)))
		{
			FRelativeBodyBakeUtils::WritePropsNotify(PropsNotify, BakeData, SampleData);
		}
	}
}

#undef LOCTEXT_NAMESPACE
