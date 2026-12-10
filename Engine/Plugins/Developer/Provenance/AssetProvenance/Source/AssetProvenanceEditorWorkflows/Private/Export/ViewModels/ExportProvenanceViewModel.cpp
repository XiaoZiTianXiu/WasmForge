// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Export/ViewModels/ExportProvenanceViewModel.h"

#include "CoreGlobals.h"
#include "Exporters/Exporter.h"
#include "Export/Data/EExportTarget.h"
#include "Export/Data/ExportedAsset.h"
#include "Export/Models/ExportedFileProvenanceWriter.h"
#include "Export/ViewModels/SidecarConflictWorkflow.h"
#include "HAL/FileManager.h"
#include "IAssetProvenanceModule.h"
#include "LogAssetProvenanceEditorWorkflows.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Provenance/Data/ProvenanceStandardRef.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenance.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenanceManager.h"
#include "Provenance/Interface/IProvenanceStandard.h"
#include "Settings/ProvenanceEditorWorkflowUserSettings.h"

namespace UE::AssetProvenanceEditorWorkflows::ExportViewModelDetail
{
static bool IsUnattended(bool bInIsAutomatedExport)
{
	return bInIsAutomatedExport || FApp::IsUnattended() || GIsRunningUnattendedScript || IsRunningCommandlet();
}

/** @return Whether -ExportedProvenanceOverwritesSidecars[=true|false] says to overwrite existing sidecars, or unset when it is absent. */
static TOptional<bool> GetCommandLineSidecarConflictChoice()
{
	const TCHAR* const CommandLine = FCommandLine::Get();

	bool bOverwrite = false;
	if (FParse::Bool(CommandLine, TEXT("ExportedProvenanceOverwritesSidecars="), bOverwrite))
	{
		return bOverwrite;
	}

	return FParse::Param(CommandLine, TEXT("ExportedProvenanceOverwritesSidecars")) ? TOptional<bool>(true) : TOptional<bool>();
}

static TOptional<bool> SkipUnattendedSidecarConflict(const FString& InSidecarPath)
{
	UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning,
		"Skipped writing the provenance sidecar '%ls' because it already exists. Pass -ExportedProvenanceOverwritesSidecars to overwrite it.",
		*InSidecarPath
		);
	return false;
}
}

namespace UE::AssetProvenanceEditorWorkflows
{
FExportProvenanceViewModel::FExportProvenanceViewModel(
	AssetProvenance::IAssetProvenanceModule& InProvenanceModule,
	AssetProvenance::IUnrealAssetProvenanceManager& InProvenanceManager,
	const FExportSettings& InSettings,
	UProvenanceEditorWorkflowUserSettings& InUserSettings
	)
	: ProvenanceModule(InProvenanceModule)
	, ProvenanceManager(InProvenanceManager)
	, Settings(InSettings)
	, UserSettings(&InUserSettings)
{
}

FExportProvenanceViewModel::~FExportProvenanceViewModel()
{
	FCoreDelegates::OnEndFrame.RemoveAll(this);
}

void FExportProvenanceViewModel::HandleAssetExported(const FExportedAsset& InExportedAsset)
{
	using namespace AssetProvenance;

	UObject* const Asset = InExportedAsset.Object.Get();
	const UExporter* const Exporter = InExportedAsset.Exporter.Get();
	if (Settings.Mode == EExportMode::Disabled || !Asset || !Exporter)
	{
		return;
	}

	const TValueOrError<TSharedRef<IUnrealAssetProvenance>, FFindProvenanceError> Found = ProvenanceManager.FindProvenance(*Asset);
	if (Found.HasError())
	{
		return;
	}

	RequestFinishOperationAtEndOfFrame();
	const bool bIsAttended = !ExportViewModelDetail::IsUnattended(InExportedAsset.bAutomated);

	// In this case, we don't know where to place provenance data. We'll implement this if it's needed.
	if (Exporter->GetFileCount(Asset) > 1)
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning,
			"Provenance was not exported for '%ls', because exporting provenance is not supported yet for assets that export to several files.",
			*Asset->GetPathName()
			);
		NumNotSupportedInOperation += bIsAttended ? 1 : 0;
		return;
	}

	const bool bExported = ExportProvenance(Found.GetValue(), InExportedAsset.Filename, bIsAttended);
	NumFailedInOperation += !bExported && bIsAttended ? 1 : 0;
}

bool FExportProvenanceViewModel::ExportProvenance(
	const TSharedRef<AssetProvenance::IUnrealAssetProvenance>& InProvenance, const FString& InFile, bool bInIsAttended
	)
{
	using namespace AssetProvenance;

	const TOptional<FProvenanceStandardRef> Standard = ProvenanceModule.GetStandardByName(InProvenance->GetStandardIdentifier());
	if (!Standard)
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "Provenance was not exported to '%ls', because its standard '%ls' is not registered.",
			*InFile, *InProvenance->GetStandardIdentifier().ToString()
			);
		return false;
	}

	const TOptional<EExportTarget> Target = ExportedFileProvenanceWriter::GetTarget(Settings.Mode, *Standard->Standard, InFile);
	// Unset only when exporting provenance is disabled, so nothing was asked for.
	if (!Target)
	{
		return true;
	}

	const FString SidecarPath = ExportedFileProvenanceWriter::GetSidecarPath(*Standard->Standard, InFile);

	static_assert(static_cast<int32>(EExportTarget::Count) == 3, "EExportTarget gained a value; handle it below.");
	switch (*Target)
	{
	case EExportTarget::Embed:
		return ExportedFileProvenanceWriter::Embed(*InProvenance, InFile);
	case EExportTarget::Sidecar:
		return ExportSidecar(InProvenance, InFile, SidecarPath, bInIsAttended);
	case EExportTarget::EmbedAndSidecar:
		// Embedded first: the sidecar binds to the file's bytes, which embedding changes.
		return ExportedFileProvenanceWriter::Embed(*InProvenance, InFile) && ExportSidecar(InProvenance, InFile, SidecarPath, bInIsAttended);
	default:
		checkNoEntry();
		return false;
	}
}

bool FExportProvenanceViewModel::ExportSidecar(
	const TSharedRef<AssetProvenance::IUnrealAssetProvenance>& InProvenance, const FString& InFile, const FString& InSidecarPath, bool bInIsAttended
	)
{
	if (!IFileManager::Get().FileExists(*InSidecarPath))
	{
		return ExportedFileProvenanceWriter::WriteSidecar(*InProvenance, InFile, InSidecarPath);
	}

	const TOptional<bool> bOverwrite = GetSidecarConflictChoice(InSidecarPath, bInIsAttended);
	if (!bOverwrite)
	{
		StartSidecarConflictWorkflow(InProvenance, InFile, InSidecarPath);
		return true;
	}

	return ResolveSidecarConflict(*InProvenance, InFile, InSidecarPath, *bOverwrite);
}

TOptional<bool> FExportProvenanceViewModel::GetSidecarConflictChoice(const FString& InSidecarPath, bool bInIsAttended) const
{
	using namespace ExportViewModelDetail;

	const TOptional<bool> CommandLineChoice = GetCommandLineSidecarConflictChoice();
	if (CommandLineChoice)
	{
		return CommandLineChoice;
	}

	const UProvenanceEditorWorkflowUserSettings* const ResolvedUserSettings = UserSettings.Get();
	const ESidecarConflictHandling Handling = ResolvedUserSettings ? ResolvedUserSettings->Export.SidecarConflict : ESidecarConflictHandling::Ask;

	static_assert(static_cast<int32>(ESidecarConflictHandling::Count) == 3, "ESidecarConflictHandling gained a value; handle it below.");
	switch (Handling)
	{
	case ESidecarConflictHandling::Ask:
		return bInIsAttended ? TOptional<bool>() : SkipUnattendedSidecarConflict(InSidecarPath);
	case ESidecarConflictHandling::Overwrite:
		return true;
	case ESidecarConflictHandling::Skip:
		return false;
	default:
		checkNoEntry();
		return false;
	}
}

void FExportProvenanceViewModel::StartSidecarConflictWorkflow(
	const TSharedRef<AssetProvenance::IUnrealAssetProvenance>& InProvenance, const FString& InFile, const FString& InSidecarPath
	)
{
	const FSidecarConflictWorkflow::FOnResolved OnResolved = FSidecarConflictWorkflow::FOnResolved::CreateRaw(
		this, &FExportProvenanceViewModel::HandleSidecarConflictResolved
		);
	PendingSidecarConflicts.Add(
		FPendingSidecarConflict{
			.Workflow = MakeUnique<FSidecarConflictWorkflow>(InSidecarPath, OnResolved),
			.Provenance = InProvenance,
			.File = InFile
		}
	);

	// Last: a view may answer straight away, which removes the pending conflict again.
	OnSidecarConflictDelegate.Broadcast(*PendingSidecarConflicts.Last().Workflow);
}

void FExportProvenanceViewModel::HandleSidecarConflictResolved(FSidecarConflictWorkflow& InWorkflow)
{
	const int32 PendingIndex = PendingSidecarConflicts.IndexOfByPredicate([&InWorkflow](const FPendingSidecarConflict& InPending)
	{
		return InPending.Workflow.Get() == &InWorkflow;
	});
	if (PendingIndex == INDEX_NONE)
	{
		return;
	}

	// Moved out, so the workflow lives until this returns and the array may change while the sidecar is written.
	const FPendingSidecarConflict Pending = MoveTemp(PendingSidecarConflicts[PendingIndex]);
	PendingSidecarConflicts.RemoveAt(PendingIndex);

	const bool bOverwrite = InWorkflow.ShouldOverwrite();
	if (InWorkflow.ShouldNotAskAgain())
	{
		RememberSidecarConflictChoice(bOverwrite);
	}

	if (Pending.Provenance->IsStale())
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "The provenance sidecar '%ls' was not written, because its asset is gone.",
			*InWorkflow.GetSidecarPath()
			);
		ReportLateFailure();
		return;
	}

	if (!ResolveSidecarConflict(*Pending.Provenance, Pending.File, InWorkflow.GetSidecarPath(), bOverwrite))
	{
		ReportLateFailure();
	}
}

void FExportProvenanceViewModel::RememberSidecarConflictChoice(bool bInOverwrite)
{
	UProvenanceEditorWorkflowUserSettings* const ResolvedUserSettings = UserSettings.Get();
	if (!ResolvedUserSettings)
	{
		return;
	}

	ResolvedUserSettings->Export.SidecarConflict = bInOverwrite ? ESidecarConflictHandling::Overwrite : ESidecarConflictHandling::Skip;
	ResolvedUserSettings->SaveConfig();
}

bool FExportProvenanceViewModel::ResolveSidecarConflict(
	AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InFile, const FString& InSidecarPath, bool bInOverwrite
	)
{
	if (!bInOverwrite)
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Log, "Kept the existing provenance sidecar '%ls'.", *InSidecarPath);
		return true;
	}

	return ExportedFileProvenanceWriter::WriteSidecar(InProvenance, InFile, InSidecarPath);
}

void FExportProvenanceViewModel::ReportLateFailure()
{
	if (bIsOperationInProgress)
	{
		++NumFailedInOperation;
		return;
	}

	OnRequestFailureNotificationDelegate.Broadcast(1);
}

void FExportProvenanceViewModel::RequestFinishOperationAtEndOfFrame()
{
	if (bIsOperationInProgress)
	{
		return;
	}

	bIsOperationInProgress = true;
	FCoreDelegates::OnEndFrame.AddRaw(this, &FExportProvenanceViewModel::FinishOperation);
}

void FExportProvenanceViewModel::FinishOperation()
{
	FCoreDelegates::OnEndFrame.RemoveAll(this);

	if (NumFailedInOperation > 0)
	{
		OnRequestFailureNotificationDelegate.Broadcast(NumFailedInOperation);
	}

	if (NumNotSupportedInOperation > 0)
	{
		OnRequestNotSupportedNotificationDelegate.Broadcast(NumNotSupportedInOperation);
	}

	bIsOperationInProgress = false;
	NumFailedInOperation = 0;
	NumNotSupportedInOperation = 0;
}
}
