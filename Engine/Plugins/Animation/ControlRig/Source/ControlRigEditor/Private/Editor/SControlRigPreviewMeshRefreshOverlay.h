// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class USkeletalMesh;

/** Tracks whether a ControlRig editor's preview skeletal mesh has changed since it was last set. */
class FControlRigPreviewMeshRefreshOverlayModel : public TSharedFromThis<FControlRigPreviewMeshRefreshOverlayModel>
{
public:
	FControlRigPreviewMeshRefreshOverlayModel() = default;
	~FControlRigPreviewMeshRefreshOverlayModel();

	/** Sets the mesh that is being monitored */
	void SetMonitoredMesh(USkeletalMesh* InPreviewMesh);

	/** True when the monitored mesh has changed since it was last set or synced. */
	bool IsStale() const;

	/** Ask the owner to re-apply the preview mesh by broadcasting OnRefreshRequested. */
	void RequestRefresh();

	/** Fires when the user clicks Refresh. The owning editor binds this to re-apply the mesh. */
	FSimpleMulticastDelegate& OnRefreshRequested();

private:
	void BindToMesh(USkeletalMesh* InPreviewMesh);
	void UnbindFromMesh();

	void HandleMeshChanged();
	void HandleAssetReimport(UObject* InReimportedAsset);

	/** Clear the stale state, treating the monitored mesh as up to date. */
	void MarkSynced();

	TWeakObjectPtr<USkeletalMesh> MonitoredMesh;
	bool bIsStale = false;

	FDelegateHandle MeshChangedHandle;
	FDelegateHandle ReimportHandle;

	FSimpleMulticastDelegate OnRefreshRequestedDelegate;
};

/** The content of the ControlRig viewport notification that offers to re-sync the preview mesh. */
class SControlRigPreviewMeshRefreshOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SControlRigPreviewMeshRefreshOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FControlRigPreviewMeshRefreshOverlayModel>& InModel);

private:
	FReply HandleRefreshClicked();

	TSharedPtr<FControlRigPreviewMeshRefreshOverlayModel> Model;
};
