// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/SControlRigPreviewMeshRefreshOverlay.h"

#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "SPrimaryButton.h"
#include "Styling/AppStyle.h"
#include "Subsystems/ImportSubsystem.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SControlRigPreviewMeshRefreshOverlay"

FControlRigPreviewMeshRefreshOverlayModel::~FControlRigPreviewMeshRefreshOverlayModel()
{
	UnbindFromMesh();
}

void FControlRigPreviewMeshRefreshOverlayModel::SetMonitoredMesh(USkeletalMesh* InPreviewMesh)
{
	UnbindFromMesh();
	MonitoredMesh = InPreviewMesh;
	BindToMesh(InPreviewMesh);
	bIsStale = false;
}

bool FControlRigPreviewMeshRefreshOverlayModel::IsStale() const
{
	return bIsStale;
}

void FControlRigPreviewMeshRefreshOverlayModel::RequestRefresh()
{
	OnRefreshRequestedDelegate.Broadcast();

	// The owner's refresh also clears the stale state by re-applying the preview mesh, but it may
	// bail out early (e.g. when there is no mesh to re-apply). Clear directly so the notification
	// always hides once a refresh was requested.
	MarkSynced();
}

FSimpleMulticastDelegate& FControlRigPreviewMeshRefreshOverlayModel::OnRefreshRequested()
{
	return OnRefreshRequestedDelegate;
}

void FControlRigPreviewMeshRefreshOverlayModel::BindToMesh(USkeletalMesh* InPreviewMesh)
{
	if (InPreviewMesh)
	{
		MeshChangedHandle = InPreviewMesh->GetOnMeshChanged().AddSP(
			this, &FControlRigPreviewMeshRefreshOverlayModel::HandleMeshChanged);
	}

	if (GEditor)
	{
		if (UImportSubsystem* ImportSubsystem = GEditor->GetEditorSubsystem<UImportSubsystem>())
		{
			ReimportHandle = ImportSubsystem->OnAssetReimport.AddSP(
				this, &FControlRigPreviewMeshRefreshOverlayModel::HandleAssetReimport);
		}
	}
}

void FControlRigPreviewMeshRefreshOverlayModel::UnbindFromMesh()
{
	if (USkeletalMesh* PreviousMesh = MonitoredMesh.Get())
	{
		if (MeshChangedHandle.IsValid())
		{
			PreviousMesh->GetOnMeshChanged().Remove(MeshChangedHandle);
		}
	}
	MeshChangedHandle.Reset();

	if (GEditor && ReimportHandle.IsValid())
	{
		if (UImportSubsystem* ImportSubsystem = GEditor->GetEditorSubsystem<UImportSubsystem>())
		{
			ImportSubsystem->OnAssetReimport.Remove(ReimportHandle);
		}
	}
	ReimportHandle.Reset();
}

void FControlRigPreviewMeshRefreshOverlayModel::HandleMeshChanged()
{
	bIsStale = true;
}

void FControlRigPreviewMeshRefreshOverlayModel::HandleAssetReimport(UObject* InReimportedAsset)
{
	const bool bAffectsMonitoredMesh = InReimportedAsset && InReimportedAsset == MonitoredMesh.Get();
	if (bAffectsMonitoredMesh)
	{
		bIsStale = true;
	}
}

void FControlRigPreviewMeshRefreshOverlayModel::MarkSynced()
{
	bIsStale = false;
}

void SControlRigPreviewMeshRefreshOverlay::Construct(
	const FArguments& InArgs,
	const TSharedRef<FControlRigPreviewMeshRefreshOverlayModel>& InModel)
{
	Model = InModel;

	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(STextBlock)
			.TextStyle(FAppStyle::Get(), "AnimViewport.MessageText")
			.Text(LOCTEXT("SkeletalMeshEditedLabel", "The skeletal mesh was edited"))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SPrimaryButton)
			.Text(LOCTEXT("RefreshSkeletalMeshLabel", "Refresh"))
			.Icon(FAppStyle::Get().GetBrush("Icons.Refresh"))
			.OnClicked(this, &SControlRigPreviewMeshRefreshOverlay::HandleRefreshClicked)
		]
	];
}

FReply SControlRigPreviewMeshRefreshOverlay::HandleRefreshClicked()
{
	if (Model.IsValid())
	{
		Model->RequestRefresh();
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
