// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "HAL/Platform.h"
#include "Misc/Optional.h"
#include "Settings/ExportSettings.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class UProvenanceEditorWorkflowUserSettings;

namespace UE::AssetProvenance
{
class IAssetProvenanceModule;
class IUnrealAssetProvenance;
class IUnrealAssetProvenanceManager;
}

namespace UE::AssetProvenanceEditorWorkflows
{
class FSidecarConflictWorkflow;
struct FExportedAsset;

/** Writes an exported asset's provenance into, or next to, the exported file, as FExportSettings asks. */
class FExportProvenanceViewModel : public FNoncopyable
{
public:

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSidecarConflict, FSidecarConflictWorkflow& /*Workflow*/);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRequestNotification, int32 /*NumFiles*/);

	/** @param InSettings Read on every export, so a change made in Project Settings applies to the next one. Must outlive this. */
	FExportProvenanceViewModel(
		AssetProvenance::IAssetProvenanceModule& InProvenanceModule UE_LIFETIMEBOUND,
		AssetProvenance::IUnrealAssetProvenanceManager& InProvenanceManager UE_LIFETIMEBOUND,
		const FExportSettings& InSettings UE_LIFETIMEBOUND,
		UProvenanceEditorWorkflowUserSettings& InUserSettings
		);
	~FExportProvenanceViewModel();

	void HandleAssetExported(const FExportedAsset& InExportedAsset);

	/**
	 * Asks the user whether an existing sidecar may be overwritten. Not broadcast for unattended exports.
	 *
	 * The workflow stays valid until Overwrite or Skip is called on it, which the view may do after returning.
	 */
	FOnSidecarConflict& OnSidecarConflict() { return OnSidecarConflictDelegate; }

	/** Broadcast when provenance could not be exported for some files: once per export operation, or once per late answer. */
	FOnRequestNotification& OnRequestFailureNotification() { return OnRequestFailureNotificationDelegate; }

	/** Broadcast at the end of an export operation in which assets with provenance exported to several files. */
	FOnRequestNotification& OnRequestNotSupportedNotification() { return OnRequestNotSupportedNotificationDelegate; }

private:

	/** A sidecar conflict the user has not answered yet, and what writing the sidecar needs once they do. */
	struct FPendingSidecarConflict
	{
		TUniquePtr<FSidecarConflictWorkflow> Workflow;
		TSharedRef<AssetProvenance::IUnrealAssetProvenance> Provenance;
		FString File;
	};

	AssetProvenance::IAssetProvenanceModule& ProvenanceModule;
	AssetProvenance::IUnrealAssetProvenanceManager& ProvenanceManager;
	const FExportSettings& Settings;
	TWeakObjectPtr<UProvenanceEditorWorkflowUserSettings> UserSettings;

	TArray<FPendingSidecarConflict> PendingSidecarConflicts;

	bool bIsOperationInProgress = false;

	/** Only counts exports that may show UI. Unattended failures are logged. */
	int32 NumFailedInOperation = 0;
	int32 NumNotSupportedInOperation = 0;

	FOnSidecarConflict OnSidecarConflictDelegate;
	FOnRequestNotification OnRequestFailureNotificationDelegate;
	FOnRequestNotification OnRequestNotSupportedNotificationDelegate;

	/**
	 * @return Whether InFile carries InProvenance as the settings ask, as far as is known now. Skipping a sidecar is not a
	 * failure, and neither is a sidecar that waits for the user's answer.
	 */
	bool ExportProvenance(
		const TSharedRef<AssetProvenance::IUnrealAssetProvenance>& InProvenance, const FString& InFile, bool bInIsAttended
		);
	bool ExportSidecar(
		const TSharedRef<AssetProvenance::IUnrealAssetProvenance>& InProvenance, const FString& InFile, const FString& InSidecarPath, bool bInIsAttended
		);

	/** @return Whether to overwrite the existing sidecar, or unset when the user has to be asked. */
	TOptional<bool> GetSidecarConflictChoice(const FString& InSidecarPath, bool bInIsAttended) const;

	void StartSidecarConflictWorkflow(
		const TSharedRef<AssetProvenance::IUnrealAssetProvenance>& InProvenance, const FString& InFile, const FString& InSidecarPath
		);
	void HandleSidecarConflictResolved(FSidecarConflictWorkflow& InWorkflow);
	void RememberSidecarConflictChoice(bool bInOverwrite);

	/** @return Whether the sidecar holds InProvenance, or was kept because InOverwrite is false. */
	bool ResolveSidecarConflict(
		AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InFile, const FString& InSidecarPath, bool bInOverwrite
		);

	/** Counts a failure into the current export operation, or reports it on its own when the operation already ended. */
	void ReportLateFailure();

	/** Schedules FinishOperation at the end of the current frame, once per operation. */
	void RequestFinishOperationAtEndOfFrame();

	/** Requests the operation's notifications and resets its state. */
	void FinishOperation();
};
}
