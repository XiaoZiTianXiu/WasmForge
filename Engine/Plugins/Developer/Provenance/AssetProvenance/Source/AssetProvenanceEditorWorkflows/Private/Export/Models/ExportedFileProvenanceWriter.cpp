// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Export/Models/ExportedFileProvenanceWriter.h"

#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "LogAssetProvenanceEditorWorkflows.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Provenance/Data/Embed/FileFormat.h"
#include "Provenance/Data/Embed/SidecarFileInfo.h"
#include "Provenance/Data/Options/UnrealAssetSignToSidecarOptions.h"
#include "Provenance/Errors/SignAndEmbedUnrealAssetError.h"
#include "Provenance/Errors/SignToSidecarUnrealAssetError.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenance.h"
#include "Provenance/Interface/IContentFileProvenance.h"
#include "Provenance/Interface/IProvenanceStandard.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenanceEditorWorkflows::ExportedFileWriterDetail
{
static bool SupportsFormat(const TArray<AssetProvenance::FFileFormat>& InFormats, const FString& InExtension)
{
	return InFormats.ContainsByPredicate([&InExtension](const AssetProvenance::FFileFormat& InFormat)
	{
		return InFormat.Extensions.ContainsByPredicate([&InExtension](const FString& InFormatExtension)
		{
			return InFormatExtension.Equals(InExtension, ESearchCase::IgnoreCase);
		});
	});
}

/** @return Whether InFile carries provenance of its own, e.g. what a passthrough exporter copied from the imported file. */
static bool CarriesEmbeddedProvenance(AssetProvenance::IProvenanceStandard& InStandard, const FString& InFile)
{
	const FString Extension = FPaths::GetExtension(InFile);
	if (!SupportsFormat(InStandard.GetFormatsSupportedForReading(), Extension))
	{
		return false;
	}

	const TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*InFile));
	return File && InStandard.ReadEmbedded(*File, Extension).IsValid();
}

static EExportTarget GetEmbedModeTarget(AssetProvenance::IProvenanceStandard& InStandard, const FString& InFile)
{
	const bool bIsEmbeddable = SupportsFormat(InStandard.GetFormatsSupportedForEmbedding(), FPaths::GetExtension(InFile));
	return bIsEmbeddable ? EExportTarget::Embed : EExportTarget::Sidecar;
}

static EExportTarget GetSidecarModeTarget(AssetProvenance::IProvenanceStandard& InStandard, const FString& InFile)
{
	if (!CarriesEmbeddedProvenance(InStandard, InFile))
	{
		return EExportTarget::Sidecar;
	}

	// Readers ignore a sidecar when the file embeds provenance of its own, so the embedded provenance is replaced as well.
	const bool bIsEmbeddable = SupportsFormat(InStandard.GetFormatsSupportedForEmbedding(), FPaths::GetExtension(InFile));
	if (!bIsEmbeddable)
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "'%ls' carries embedded provenance that cannot be replaced. Its sidecar may be ignored.",
			*InFile
			);
		return EExportTarget::Sidecar;
	}

	UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "Replacing the embedded provenance of '%ls', so that readers do not ignore its sidecar.",
		*InFile
		);
	return EExportTarget::EmbedAndSidecar;
}

static const TCHAR* GetSignAndEmbedErrorReason(AssetProvenance::ESignAndEmbedUnrealAssetErrorCode InErrorCode)
{
	using namespace AssetProvenance;

	static_assert(
		static_cast<int32>(ESignAndEmbedUnrealAssetErrorCode::Count) == 11, "ESignAndEmbedUnrealAssetErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case ESignAndEmbedUnrealAssetErrorCode::NoProvenance:
		return TEXT("the asset has no provenance to sign");
	case ESignAndEmbedUnrealAssetErrorCode::NothingToSign:
		return TEXT("there is nothing to sign");
	case ESignAndEmbedUnrealAssetErrorCode::SigningNotConfigured:
		return TEXT("signing is not configured, or its credentials could not be read");
	case ESignAndEmbedUnrealAssetErrorCode::IoError:
		return TEXT("a file could not be read or written");
	case ESignAndEmbedUnrealAssetErrorCode::SourceControlRefused:
		return TEXT("source control refused to open a file");
	case ESignAndEmbedUnrealAssetErrorCode::SensitiveDataNotStorable:
		return TEXT("the provenance holds sensitive data and no storage service is set up for it");
	case ESignAndEmbedUnrealAssetErrorCode::SensitiveDataServiceNotRegistered:
		return TEXT("the storage service for sensitive provenance data is not loaded");
	case ESignAndEmbedUnrealAssetErrorCode::SensitiveDataStoreFailed:
		return TEXT("the storage service could not store the sensitive provenance data");
	case ESignAndEmbedUnrealAssetErrorCode::SensitiveDataStale:
	case ESignAndEmbedUnrealAssetErrorCode::SensitiveDataRecordMissing:
		return TEXT("the sensitive provenance data changed while it was being signed");
	case ESignAndEmbedUnrealAssetErrorCode::GenericError:
		return TEXT("see the log above");
	default:
		checkNoEntry();
		return TEXT("");
	}
}

static const TCHAR* GetSignToSidecarErrorReason(AssetProvenance::ESignToSidecarUnrealAssetErrorCode InErrorCode)
{
	using namespace AssetProvenance;

	static_assert(
		static_cast<int32>(ESignToSidecarUnrealAssetErrorCode::Count) == 10, "ESignToSidecarUnrealAssetErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case ESignToSidecarUnrealAssetErrorCode::NoProvenance:
		return TEXT("the asset has no provenance to sign");
	case ESignToSidecarUnrealAssetErrorCode::SigningNotConfigured:
		return TEXT("signing is not configured, or its credentials could not be read");
	case ESignToSidecarUnrealAssetErrorCode::IoError:
		return TEXT("a file could not be read or written");
	case ESignToSidecarUnrealAssetErrorCode::EditInProgress:
		return TEXT("the asset's provenance is being edited");
	case ESignToSidecarUnrealAssetErrorCode::SensitiveDataNotStorable:
		return TEXT("the provenance holds sensitive data and no storage service is set up for it");
	case ESignToSidecarUnrealAssetErrorCode::SensitiveDataServiceNotRegistered:
		return TEXT("the storage service for sensitive provenance data is not loaded");
	case ESignToSidecarUnrealAssetErrorCode::SensitiveDataStoreFailed:
		return TEXT("the storage service could not store the sensitive provenance data");
	case ESignToSidecarUnrealAssetErrorCode::SensitiveDataStale:
	case ESignToSidecarUnrealAssetErrorCode::SensitiveDataRecordMissing:
		return TEXT("the sensitive provenance data changed while it was being signed");
	case ESignToSidecarUnrealAssetErrorCode::GenericError:
		return TEXT("see the log above");
	default:
		checkNoEntry();
		return TEXT("");
	}
}

/** @return Whether InDestinationFile was written with InSourceFile's content and InProvenance embedded in it. */
static bool SignAndEmbedToFile(
	AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InSourceFile, const FString& InDestinationFile
	)
{
	using namespace AssetProvenance;

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	const TUniquePtr<IFileHandle> Source(PlatformFile.OpenRead(*InSourceFile));
	// Signing seeks back over what it already wrote, so the destination must be readable too.
	const TUniquePtr<IFileHandle> Destination(PlatformFile.OpenWrite(*InDestinationFile, /*bAppend*/ false, /*bAllowRead*/ true));
	if (!Source || !Destination)
	{
		const FString& FailedFile = Source ? InDestinationFile : InSourceFile;
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "Provenance was not embedded into '%ls', because '%ls' could not be opened.",
			*InSourceFile, *FailedFile
			);
		return false;
	}

	const TValueOrError<void, FSignAndEmbedUnrealAssetError> Signed = InProvenance.SignAndEmbedTo(
		*Source, *Destination, FPaths::GetExtension(InSourceFile)
		);
	if (Signed.HasError())
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "Provenance was not embedded into '%ls', because %ls.",
			*InSourceFile, GetSignAndEmbedErrorReason(Signed.GetError().ErrorCode)
			);
		return false;
	}

	return true;
}

/** @return Whether InSidecarPath was written with InProvenance signed against InFile. */
static bool SignToSidecarFile(AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InFile, const FString& InSidecarPath)
{
	using namespace AssetProvenance;

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	const TUniquePtr<IFileHandle> Content(PlatformFile.OpenRead(*InFile));
	const TUniquePtr<IFileHandle> Sidecar(PlatformFile.OpenWrite(*InSidecarPath));
	if (!Content || !Sidecar)
	{
		const FString& FailedFile = Content ? InSidecarPath : InFile;
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "The provenance sidecar '%ls' was not written, because '%ls' could not be opened.",
			*InSidecarPath, *FailedFile
			);
		return false;
	}

	const FUnrealAssetSignToSidecarOptions Options{ .Flags = EUnrealAssetSignToSidecarFlags::AddConvertedAction };
	const TValueOrError<void, FSignToSidecarUnrealAssetError> Signed = InProvenance.SignToSidecar(
		*Content, *Sidecar, FPaths::GetExtension(InFile), Options
		);
	if (Signed.HasError())
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "The provenance sidecar '%ls' was not written, because %ls.",
			*InSidecarPath, GetSignToSidecarErrorReason(Signed.GetError().ErrorCode)
			);
		return false;
	}

	return true;
}
}

namespace UE::AssetProvenanceEditorWorkflows::ExportedFileProvenanceWriter
{
TOptional<EExportTarget> GetTarget(EExportMode InMode, AssetProvenance::IProvenanceStandard& InStandard, const FString& InFile)
{
	using namespace ExportedFileWriterDetail;

	static_assert(static_cast<int32>(EExportMode::Count) == 3, "EExportMode gained a value; handle it below.");
	switch (InMode)
	{
	case EExportMode::Disabled:
		return {};
	case EExportMode::Embed:
		return GetEmbedModeTarget(InStandard, InFile);
	case EExportMode::Sidecar:
		return GetSidecarModeTarget(InStandard, InFile);
	default:
		checkNoEntry();
		return {};
	}
}

FString GetSidecarPath(const AssetProvenance::IProvenanceStandard& InStandard, const FString& InFile)
{
	return FPaths::SetExtension(InFile, InStandard.GetSidecarInfo().FileExtension);
}

bool Embed(AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InFile)
{
	using namespace ExportedFileWriterDetail;

	// No standard embeds in place, so the signed copy goes to a temporary file that then replaces the export.
	const FString Extension = TEXT(".") + FPaths::GetExtension(InFile);
	const FString TempFile = FPaths::CreateTempFilename(*FPaths::GetPath(InFile), TEXT("ProvenanceExport"), *Extension);
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*TempFile, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true); };

	if (!SignAndEmbedToFile(InProvenance, InFile, TempFile))
	{
		return false;
	}

	if (!IFileManager::Get().Move(*InFile, *TempFile, /*bReplace*/ true))
	{
		UE_LOGF(LogAssetProvenanceEditorWorkflows, Warning, "Provenance was not embedded into '%ls', because it could not be replaced.", *InFile);
		return false;
	}

	return true;
}

bool WriteSidecar(AssetProvenance::IUnrealAssetProvenance& InProvenance, const FString& InFile, const FString& InSidecarPath)
{
	if (!ExportedFileWriterDetail::SignToSidecarFile(InProvenance, InFile, InSidecarPath))
	{
		// A sidecar that does not bind to the file is worse than none.
		IFileManager::Get().Delete(*InSidecarPath, /*bRequireExists*/ false, /*bEvenReadOnly*/ false, /*bQuiet*/ true);
		return false;
	}

	return true;
}
}
