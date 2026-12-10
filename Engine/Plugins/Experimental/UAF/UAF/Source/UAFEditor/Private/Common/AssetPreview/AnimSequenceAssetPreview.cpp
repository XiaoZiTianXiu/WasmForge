// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimSequenceAssetPreview.h"

#include "AdvancedPreviewScene.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSequenceHelpers.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimTypes.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "AnimPreviewInstance.h"
#include "EditorViewportClient.h"
#include "SWorkspaceViewport.h"

#include "Common/AssetPreview/Extensions/UAFCameraLockPreviewExtension.h"
#include "Common/AssetPreview/Extensions/UAFCurvePanelExtension.h"
#include "Common/AssetPreview/Extensions/UAFNotifyPanelExtension.h"
#include "Common/AssetPreview/Extensions/UAFRootMotionPreviewExtension.h"

namespace UE::UAF::Editor
{

//////////////////////////////////////////////////////////////////////////
// FAnimSequenceAssetPreviewFactory

TSharedRef<IUAFAssetPreview> FAnimSequenceAssetPreviewFactory::CreateAssetPreviewWidget(TSharedPtr<FAssetEditorToolkit> InAssetEditorToolkit, const FAssetData& InAssetData) const
{
	return SNew(SAnimSequenceAssetPreview, InAssetEditorToolkit, InAssetData);
}

const UStruct* FAnimSequenceAssetPreviewFactory::GetPreviewType() const
{
	return UAnimSequence::StaticClass();
}

//////////////////////////////////////////////////////////////////////////
// SAnimSequenceAssetPreview

const UStruct* SAnimSequenceAssetPreview::GetAssetPreviewType() const
{
	return UAnimSequence::StaticClass();
}

bool SAnimSequenceAssetPreview::OnSameTypeAssetSelected(const FAssetData& InAssetData)
{
	bool bAssetValidForPreview = false;

	USkeletalMesh* MeshToUse = nullptr;
	UClass* AssetClass = FindObject<UClass>(CachedCurrentAssetData.AssetClassPath);
	if (AssetClass->IsChildOf(UAnimationAsset::StaticClass()) && CachedCurrentAssetData.IsAssetLoaded() && CachedCurrentAssetData.GetAsset())
	{
		UAnimationAsset* Asset = StaticCast<UAnimationAsset*>(CachedCurrentAssetData.GetAsset());
		USkeleton* Skeleton = Asset->GetSkeleton();
		if (Skeleton)
		{
			MeshToUse = Skeleton->GetAssetPreviewMesh(Asset);
		}

		if (MeshToUse && PreviewComponent)
		{
			if (PreviewComponent->GetSkeletalMeshAsset() != MeshToUse)
			{
				PreviewComponent->SetSkeletalMesh(MeshToUse);
			}

			PreviewComponent->EnablePreview(true, Asset);
			PreviewComponent->PreviewInstance->PlayAnim(true);

			CachedTrajectorySamples.Reset();
			if (UAnimSequenceBase* AnimSequence = Cast<UAnimSequenceBase>(Asset))
			{
				const float AnimLength = AnimSequence->GetPlayLength();
				const int32 NumFrames = FMath::FloorToInt(AnimLength * AnimSequence->GetSamplingFrameRate().AsDecimal());
				const int32 NumSamples = FMath::Clamp(NumFrames, 4, 200);
				CachedTrajectorySamples.Reserve(NumSamples + 1);

				const FTransform& ReferenceTransform = PreviewComponent->RootMotionReferenceTransform;

				for (int32 SampleIndex = 0; SampleIndex <= NumSamples; ++SampleIndex)
				{
					const float SampleTime = (static_cast<float>(SampleIndex) / static_cast<float>(NumSamples)) * AnimLength;

					FUAFTrajectoryPreviewSample Sample;
					Sample.DeltaTransform = UE::Anim::ExtractRootMotionFromAnimationAsset(AnimSequence, nullptr, 0.f, SampleTime);
					Sample.RootBoneRotation = ReferenceTransform.InverseTransformRotation(
						AnimSequence->ExtractRootTrackTransform(FAnimExtractContext(static_cast<double>(SampleTime)), nullptr).GetRotation());
					CachedTrajectorySamples.Add(Sample);
				}
			}

			BroadcastAssetChanged();

			bAssetValidForPreview = true;
		}
	}

	ViewportWidget->SetVisibility(bAssetValidForPreview ? EVisibility::Visible : EVisibility::Hidden);
	return bAssetValidForPreview;
}

void SAnimSequenceAssetPreview::RegisterExtensions(TArray<TSharedRef<IUAFPreviewExtension>>& OutExtensions)
{
	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakTimeline = StaticCastSharedRef<IUAFAssetViewportTimelinePreview>(SharedThis(this));
	TWeakPtr<IUAFViewportCameraController> WeakCamera = StaticCastSharedRef<IUAFViewportCameraController>(SharedThis(this));
	TWeakPtr<IUAFRootMotionPreviewProvider> WeakRootMotion = StaticCastSharedRef<IUAFRootMotionPreviewProvider>(SharedThis(this));

	// Registration order controls toggle button left-to-right order and per-frame tick order.
	// Root Motion must tick before Camera Lock so the capsule has moved before the camera samples it.
	OutExtensions.Add(MakeShared<FUAFCurvePanelExtension>(WeakTimeline));
	OutExtensions.Add(MakeShared<FUAFNotifyPanelExtension>(WeakTimeline));
	OutExtensions.Add(MakeShared<FUAFRootMotionPreviewExtension>(WeakTimeline, WeakRootMotion));
	OutExtensions.Add(MakeShared<FUAFCameraLockPreviewExtension>(WeakTimeline, WeakCamera));
}

void SAnimSequenceAssetPreview::OnCustomizePreviewScene(FAdvancedPreviewScene& InPreviewScene, FEditorViewportClient& InEditorViewportClient)
{
	PreviewComponent = NewObject<UDebugSkelMeshComponent>();
	PreviewComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	InPreviewScene.AddComponent(PreviewComponent, FTransform::Identity);

	IUAFAssetViewportTimelinePreview::OnCustomizePreviewScene(InPreviewScene, InEditorViewportClient);
}

UAnimSingleNodeInstance* SAnimSequenceAssetPreview::GetPreviewInstance() const
{
	return (PreviewComponent && PreviewComponent->IsPreviewOn()) ? PreviewComponent->PreviewInstance : nullptr;
}

bool SAnimSequenceAssetPreview::IsPlaying() const
{
	UAnimSingleNodeInstance* Instance = GetPreviewInstance();
	return Instance && Instance->IsPlaying();
}

bool SAnimSequenceAssetPreview::IsReverse() const
{
	UAnimSingleNodeInstance* Instance = GetPreviewInstance();
	return Instance && Instance->IsReverse();
}

bool SAnimSequenceAssetPreview::IsLooping() const
{
	UAnimSingleNodeInstance* Instance = GetPreviewInstance();
	return Instance && Instance->IsLooping();
}

float SAnimSequenceAssetPreview::GetCurrentTime() const
{
	UAnimSingleNodeInstance* Instance = GetPreviewInstance();
	return Instance ? Instance->GetCurrentTime() : 0.f;
}

float SAnimSequenceAssetPreview::GetLength() const
{
	UAnimSingleNodeInstance* Instance = GetPreviewInstance();
	return Instance ? Instance->GetLength() : 0.f;
}

float SAnimSequenceAssetPreview::GetPlayRate() const
{
	UAnimSingleNodeInstance* Instance = GetPreviewInstance();
	return Instance ? Instance->GetPlayRate() : 1.f;
}

void SAnimSequenceAssetPreview::SetPlaying(bool bPlay)
{
	if (UAnimSingleNodeInstance* Instance = GetPreviewInstance())
	{
		Instance->SetPlaying(bPlay);
	}
}

void SAnimSequenceAssetPreview::SetReverse(bool bReverse)
{
	if (UAnimSingleNodeInstance* Instance = GetPreviewInstance())
	{
		Instance->SetReverse(bReverse);
	}
}

void SAnimSequenceAssetPreview::SetLooping(bool bLoop)
{
	if (UAnimSingleNodeInstance* Instance = GetPreviewInstance())
	{
		Instance->SetLooping(bLoop);
	}
}

void SAnimSequenceAssetPreview::SetCurrentTime(float Time)
{
	if (UAnimSingleNodeInstance* Instance = GetPreviewInstance())
	{
		Instance->SetPosition(Time, /*bFireNotifies=*/false);
	}
}

void SAnimSequenceAssetPreview::SetPlayRate(float Rate)
{
	if (UAnimSingleNodeInstance* Instance = GetPreviewInstance())
	{
		Instance->SetPlayRate(Rate);
	}
}

void SAnimSequenceAssetPreview::StepForward()
{
	if (UAnimSingleNodeInstance* Instance = GetPreviewInstance())
	{
		Instance->SetPlaying(false);
		Instance->StepForward();
	}
}

void SAnimSequenceAssetPreview::StepBackward()
{
	if (UAnimSingleNodeInstance* Instance = GetPreviewInstance())
	{
		Instance->SetPlaying(false);
		Instance->StepBackward();
	}
}

FVector SAnimSequenceAssetPreview::GetTrackedActorLocation() const
{
	return PreviewComponent ? PreviewComponent->GetComponentLocation() : FVector::ZeroVector;
}

FVector SAnimSequenceAssetPreview::GetCameraLocation() const
{
	if (ViewportWidget.IsValid())
	{
		if (TSharedPtr<FEditorViewportClient> Client = ViewportWidget->GetViewportClient())
		{
			return Client->GetViewLocation();
		}
	}
	return FVector::ZeroVector;
}

void SAnimSequenceAssetPreview::SetCameraLocation(FVector InLocation)
{
	if (ViewportWidget.IsValid())
	{
		if (TSharedPtr<FEditorViewportClient> Client = ViewportWidget->GetViewportClient())
		{
			Client->SetViewLocation(InLocation);
		}
	}
}

void SAnimSequenceAssetPreview::GetTrajectorySamples(TArray<FUAFTrajectoryPreviewSample>& OutSamples) const
{
	OutSamples = CachedTrajectorySamples;
}

float SAnimSequenceAssetPreview::GetSamplingFrameRate() const
{
	if (UAnimSequenceBase* Sequence = Cast<UAnimSequenceBase>(GetCurrentAsset()))
	{
		return Sequence->GetSamplingFrameRate().AsDecimal();
	}
	return 30.f;
}

FTransform SAnimSequenceAssetPreview::GetRootMotionReferenceTransform() const
{
	return PreviewComponent ? PreviewComponent->RootMotionReferenceTransform : FTransform::Identity;
}

FVector SAnimSequenceAssetPreview::GetCurrentRootLocation() const
{
	return PreviewComponent ? PreviewComponent->GetComponentLocation() : FVector::ZeroVector;
}

bool SAnimSequenceAssetPreview::DoesCurrentAssetHaveRootMotion() const
{
	return PreviewComponent && PreviewComponent->DoesCurrentAssetHaveRootMotion();
}

void SAnimSequenceAssetPreview::ConsumeRootMotion()
{
	if (PreviewComponent)
	{
		// Large floor bounds disable wrapping. 
		static constexpr float Extent = 50000.f;

		// Passing 1 for Z axis since we don't consider height for staying in preview world floor
		static const FVector FloorMin(-Extent, -Extent, -1.f);
		static const FVector FloorMax( Extent,  Extent,  1.f);

		// ConsumeRootMotion is a no-op when mode == Ignore.
		PreviewComponent->ConsumeRootMotion(FloorMin, FloorMax);
	}
}

void SAnimSequenceAssetPreview::ResetPreviewTransform()
{
	if (PreviewComponent)
	{
		PreviewComponent->SetRelativeTransform(FTransform::Identity);
	}
}

void SAnimSequenceAssetPreview::SetRootMotionMode(EUAFRootMotionPreviewMode Mode)
{
	if (!PreviewComponent)
	{
		return;
	}

	// Note: EUAFRootMotionPreviewMode exists as we don't necessarily want
	// to bind our entire UAF preview API to debug skel mesh comp.
	EProcessRootMotionMode Native;
	switch (Mode)
	{
		case EUAFRootMotionPreviewMode::Loop:
			Native = EProcessRootMotionMode::Loop;
			break;
		case EUAFRootMotionPreviewMode::LoopAndReset:
			Native = EProcessRootMotionMode::LoopAndReset;
			break;
		case EUAFRootMotionPreviewMode::Ignore:
		default:
			Native = EProcessRootMotionMode::Ignore;
			break;
	}
	PreviewComponent->SetProcessRootMotionMode(Native);
}

void SAnimSequenceAssetPreview::SetPreviewFloorVisible(bool bVisible)
{
	if (PreviewScene)
	{
		PreviewScene->SetFloorVisibility(bVisible, /*bDirect=*/true);
	}
}


} // namespace UE::UAF::Editor
