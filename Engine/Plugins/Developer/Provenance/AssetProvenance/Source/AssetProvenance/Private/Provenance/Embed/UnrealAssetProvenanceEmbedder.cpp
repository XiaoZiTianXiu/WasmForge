// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Embed/UnrealAssetProvenanceEmbedder.h"

#include "Editor.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/UnrealMemory.h"
#include "IO/IoHash.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "LogAssetProvenance.h"
#include "Math/NumericLimits.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Provenance/AssetUserData/ProvenanceAssetUserData.h"
#include "Provenance/ProvenanceUserDataUtils.h"
#include "SourceControlHelpers.h"
#include "Templates/Casts.h"
#include "Templates/SubclassOf.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace UE::AssetProvenance::UassetEmbedderDetail
{
/**
 * What an Unreal asset is called as a media type.
 *
 * No standard is expected to have a handler for it and none needs one: the data is handed to whoever checks it rather
 * than extracted from the asset's own bytes. The vendor tree is where RFC 6838 puts formats with no IANA registration,
 * and this says which kind of bytes these are where application/octet-stream would say only that there are some.
 */
constexpr const TCHAR* UassetFormat = TEXT("application/vnd.epicgames.unreal.uasset");

/** @return Where InAsset's package is on disk, or empty if it has none. */
static FString GetPackageFilePath(const UObject& InAsset)
{
	const UPackage* const Package = InAsset.GetPackage();
	return Package ? FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()) : FString();
}

/**
 * Opens InPackagePath for edit, so that the signed package can replace it later.
 *
 * Done before anything is signed rather than at the point of the write, because a signature spent on a package nobody
 * can write is a signature wasted.
 *
 * @return Which error to report, or unset once the file can be written. The reason for a failure is already logged.
 */
static TOptional<ESignAndEmbedErrorCode> MakePackageWritable(const FString& InPackagePath)
{
	if (USourceControlHelpers::IsEnabled() && !USourceControlHelpers::CheckOutOrAddFile(InPackagePath))
	{
		UE_LOGF(LogAssetProvenance, Warning, "Source control would not open '%ls' for edit, so provenance cannot be signed into it: %ls",
			*InPackagePath, *USourceControlHelpers::LastErrorMsg().ToString()
			);
		return ESignAndEmbedErrorCode::SourceControlRefused;
	}

	// Checked afterwards rather than instead: source control may be switched off, or may leave the flag set.
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	const bool bIsReadOnly = PlatformFile.FileExists(*InPackagePath) && PlatformFile.IsReadOnly(*InPackagePath);
	if (bIsReadOnly && !PlatformFile.SetReadOnly(*InPackagePath, false))
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' is read-only and the flag could not be cleared.", *InPackagePath);
		return ESignAndEmbedErrorCode::IoError;
	}

	return {};
}

/**
 * @return Where to save InPackage while it is being signed against.
 *
 * Under the project's intermediate directory rather than beside the asset, because a staged package is derived and
 * disposable, and one sitting in the content tree would be read as an asset in its own right. Unique per call, so
 * neither a file left behind by a crashed session nor two signatures running at once can collide.
 */
static FString MakeStagingPath(const UPackage& InPackage)
{
	const FString StagingDirectory = FPaths::ProjectIntermediateDir() / TEXT("Provenance");
	const FString Prefix = FPackageName::GetShortName(InPackage.GetName());
	return FPaths::CreateTempFilename(*StagingDirectory, *Prefix, *FPackageName::GetAssetPackageExtension());
}

/**
 * Saves InPackage to InStagingPath instead of to where its asset lives.
 *
 * @return Whether the staged package is the single file at InStagingPath. The reason for a failure is already logged.
 */
static bool StagePackage(UPackage& InPackage, const FString& InStagingPath)
{
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(InStagingPath), /*Tree*/ true);

	// Created before the save because EndEditorSave queues whatever filename it was handed for source control auto-add,
	// and a file that already exists is not a candidate for it. A staged package has no business in a changelist.
	if (!FFileHelper::SaveArrayToFile(TConstArrayView<uint8>(), *InStagingPath))
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' could not be created to stage a package in.", *InStagingPath);
		return false;
	}

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Standalone;
	// SAVE_KeepDirty keeps the package dirty until the .uasset is written; marked clean now, the editor could close on real edits unprompted.
	// SAVE_FromAutosave is the engine's signal that a write is not the asset arriving at its home, which is exactly what a staged save is.
	// Without it every PreSave subscriber treats this as the real save: unsaved-edit tracking clears and assets rewrite themselves on save.
	SaveArgs.SaveFlags = SAVE_KeepDirty | SAVE_FromAutosave;
	if (!GEditor->SavePackage(&InPackage, nullptr, *InStagingPath, SaveArgs))
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' could not be saved to '%ls' to be signed against.", *InPackage.GetName(), *InStagingPath);
		return false;
	}

	TArray<FString> StagedFiles;
	const FString StagedWildcard = FPaths::GetBaseFilename(InStagingPath, /*bRemovePath*/ false) + TEXT(".*");
	IFileManager::Get().FindFiles(StagedFiles, *StagedWildcard, /*Files*/ true, /*Directories*/ false);
	if (StagedFiles.Num() != 1)
	{
		// A package save writes a second file only with [Core.System.Experimental] EnablePackageSidecarSaving on, which is
		// off by default. Committing the package while a sidecar of it stayed behind would lose the payloads in it.
		UE_LOGF(LogAssetProvenance, Warning, "Staging '%ls' produced %d files rather than one, which signing into a .uasset does not handle.",
			*InPackage.GetName(), StagedFiles.Num()
			);
		return false;
	}

	return true;
}

/** @return InAsset cast to the interface its user data lives on, or null if it can't host provenance data. The reason for a failure is already logged. */
static IInterface_AssetUserData* ValidateHost(UObject& InAsset, const FString& InPackagePath)
{
	IInterface_AssetUserData* const UserDataOwner = Cast<IInterface_AssetUserData>(&InAsset);
	if (!UserDataOwner)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' is a %ls, which does not support asset user data, so its package cannot host provenance data.",
			*InAsset.GetPathName(), *InAsset.GetClass()->GetName()
			);
		return nullptr;
	}

	if (InPackagePath.IsEmpty())
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' has no package on disk to host provenance data.", *InAsset.GetPathName());
		return nullptr;
	}

	return UserDataOwner;
}

/** @return Asset cast to the interface its user data lives on, or null if it or InRequestedSize can't host a reservation. The reason for a failure is already logged. */
static IInterface_AssetUserData* ValidateReservationRequest(UObject& InAsset, const FString& InPackagePath, uint64 InRequestedSize)
{
	IInterface_AssetUserData* const UserDataOwner = ValidateHost(InAsset, InPackagePath);
	if (!UserDataOwner)
	{
		return nullptr;
	}

	// A run of zeroes would be indistinguishable from any other run of zeroes in the package, so the reservation opens
	// with something unrepeatable to find it by.
	if (InRequestedSize < sizeof(FGuid))
	{
		UE_LOGF(LogAssetProvenance, Warning, "A reservation of %" UINT64_FMT " bytes is too small to mark, so it could not be found again in the saved package.", InRequestedSize);
		return nullptr;
	}

	if (InRequestedSize > static_cast<uint64>(TNumericLimits<int32>::Max()))
	{
		UE_LOGF(LogAssetProvenance, Warning, "A reservation of %" UINT64_FMT " bytes is more than an asset user data payload can hold.", InRequestedSize);
		return nullptr;
	}

	return UserDataOwner;
}

/** Where a committed package's payload lands in memory. */
struct FCommitTarget
{
	UObject* Asset = nullptr;
	UProvenanceAssetUserData* UserData = nullptr;
	FProvenanceDataPayload* Payload = nullptr;
};

/** @return The asset, its provenance user data and the payload for InStandardIdentifier, or unset if any is gone, logging why. */
static TOptional<FCommitTarget> FindCommitTarget(const TWeakObjectPtr<UObject>& InAsset, FName InStandardIdentifier, const FString& InPackagePath)
{
	UObject* const ResolvedAsset = InAsset.Get();
	if (!ResolvedAsset)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The asset that reserved '%ls' no longer exists, so there is nothing left for the signed package to describe.", *InPackagePath);
		return {};
	}

	UProvenanceAssetUserData* const UserData = ProvenanceUserDataUtils::FindProvenanceUserData(*ResolvedAsset);
	FProvenanceDataPayload* const StoredPayload = UserData ? UserData->ProvenanceDataByStandard.Find(InStandardIdentifier) : nullptr;
	if (!StoredPayload)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The reservation has gone from '%ls' in memory, so committing the signed package would leave the two disagreeing.",
			*ResolvedAsset->GetPathName()
			);
		return {};
	}

	return FCommitTarget{ .Asset = ResolvedAsset, .UserData = UserData, .Payload = StoredPayload };
}
}

namespace UE::AssetProvenance
{
FUnrealAssetProvenanceEmbedder::FUnrealAssetProvenanceEmbedder(UObject& InAsset, FName InStandardIdentifier, TFunction<bool()> InBeforeCommit)
	: Asset(&InAsset)
	, StandardIdentifier(InStandardIdentifier)
	, BeforeCommit(MoveTemp(InBeforeCommit))
	, PackagePath(UassetEmbedderDetail::GetPackageFilePath(InAsset))
{}

FUnrealAssetProvenanceEmbedder::~FUnrealAssetProvenanceEmbedder()
{
	DiscardStagedPackage();
}

TValueOrError<FHostFileInfo, FSignAndEmbedError> FUnrealAssetProvenanceEmbedder::ReserveProvenanceData(uint64 InRequestedSize)
{
	// Cleared up front, so that a reservation replacing an earlier one leaves nothing describing the earlier layout if it
	// fails part way through, and no staged package of it on disk.
	Regions = FPackageRegions();
	DiscardStagedPackage();

	UObject* const ResolvedAsset = Asset.Get();
	if (!ResolvedAsset)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The asset that reserved '%ls' no longer exists.", *PackagePath);
		return MakeError<FSignAndEmbedError>(ESignAndEmbedErrorCode::IoError);
	}

	IInterface_AssetUserData* const UserDataOwner = UassetEmbedderDetail::ValidateReservationRequest(*ResolvedAsset, PackagePath, InRequestedSize);
	if (!UserDataOwner)
	{
		return MakeError<FSignAndEmbedError>(ESignAndEmbedErrorCode::IoError);
	}

	// Only on the first reservation: a replacing one is only ever asked for because the first one worked, so the file is
	// already open for edit.
	if (!PreviousPayload.IsSet())
	{
		const TOptional<ESignAndEmbedErrorCode> WritableError = UassetEmbedderDetail::MakePackageWritable(PackagePath);
		if (WritableError.IsSet())
		{
			return MakeError<FSignAndEmbedError>(*WritableError);
		}
	}

	const TOptional<ESignAndEmbedErrorCode> StageError = WriteZeroedPayloadAndStagePackage(*UserDataOwner, InRequestedSize);
	if (StageError.IsSet())
	{
		return MakeError<FSignAndEmbedError>(*StageError);
	}

	TOptional<FHostFileInfo> Host = LocateReservedRegions(InRequestedSize);
	if (!Host)
	{
		return MakeError<FSignAndEmbedError>(ESignAndEmbedErrorCode::IoError);
	}

	return MakeValue(MoveTemp(*Host));
}

bool FUnrealAssetProvenanceEmbedder::PatchProvenanceData(
	TConstArrayView<uint8> InProvenanceData, TFunctionRef<bool(IFileHandle&)> InIsPatchAcceptable
	)
{
	if (!Regions.IsValid() || StagingPath.IsEmpty())
	{
		UE_LOGF(LogAssetProvenance, Warning, "Nothing is reserved for '%ls', so there is nowhere to write provenance data.", *PackagePath);
		return false;
	}

	// Logged on every run, so what a payload actually costs is on record and the reservation estimate can be tuned to it.
	UE_LOGF(LogAssetProvenance, Display, "Writing %d bytes of provenance data into the %" INT64_FMT " reserved for '%ls'.",
		InProvenanceData.Num(), Regions.PayloadSize, *PackagePath
		);

	TArray<uint8> PackageBytes;
	if (!FFileHelper::LoadFileToArray(PackageBytes, *StagingPath))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The staged package '%ls' could not be read back to patch the provenance data into it.", *StagingPath);
		return false;
	}

	// Regions must still describe exactly what was excluded when the host file was hashed for signing. Re-locating the
	// marker independently and comparing catches Regions and the staged package having drifted apart - which would
	// otherwise let a relocated-but-still-in-bounds payload be patched at the wrong offsets, producing a package that
	// does not match what was signed.
	FPackageRegions NewRegionsCheck;
	if (!FindPackageRegions(PackageBytes, Marker, Regions.PayloadSize, NewRegionsCheck))
	{
		return false;
	}

	// PayloadSize isn't compared: it was passed in as an input to both calls, so it always matches by construction.
	const bool bRegionsUnchanged = NewRegionsCheck.PayloadOffset == Regions.PayloadOffset
		&& NewRegionsCheck.SavedHashOffset == Regions.SavedHashOffset
		&& NewRegionsCheck.SavedHashEnd == Regions.SavedHashEnd;
	if (!bRegionsUnchanged)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The staged package '%ls' no longer matches the layout its provenance data was signed against.", *StagingPath);
		return false;
	}

	if (!PatchPackage(PackageBytes, Regions, InProvenanceData))
	{
		return false;
	}

	if (!FFileHelper::SaveArrayToFile(PackageBytes, *StagingPath))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The patched package could not be written back to '%ls'.", *StagingPath);
		return false;
	}

	{
		const TUniquePtr<IFileHandle> PatchedHost(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*StagingPath));
		if (!PatchedHost)
		{
			UE_LOGF(LogAssetProvenance, Warning, "The patched package '%ls' could not be opened to be checked.", *StagingPath);
			return false;
		}

		if (!InIsPatchAcceptable(*PatchedHost))
		{
			return false;
		}
	}

	// Checked before BeforeCommit commits the sensitive data, so a failure leaves no committed records that nothing references.
	if (!UassetEmbedderDetail::FindCommitTarget(Asset, StandardIdentifier, PackagePath))
	{
		return false;
	}

	bCommitRefused = BeforeCommit && !BeforeCommit();
	if (bCommitRefused)
	{
		return false;
	}

	return CommitStagedPackage(InProvenanceData);
}

void FUnrealAssetProvenanceEmbedder::AbandonReservation()
{
	Regions = FPackageRegions();
	DiscardStagedPackage();
	if (!PreviousPayload.IsSet())
	{
		return;
	}

	UObject* const ResolvedAsset = Asset.Get();
	if (!ResolvedAsset)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The asset that reserved '%ls' no longer exists, so the reservation in it cannot be undone.", *PackagePath);
		return;
	}

	UProvenanceAssetUserData* const UserData = ProvenanceUserDataUtils::FindProvenanceUserData(*ResolvedAsset);
	if (!UserData)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' no longer carries provenance user data, so the reservation in it cannot be undone.", *ResolvedAsset->GetPathName());
		return;
	}

	ResolvedAsset->Modify();
	UserData->Modify();
	if (PreviousPayload->IsEmpty())
	{
		// The asset stored nothing for this standard before, so an empty payload left behind would still claim it does.
		UserData->ProvenanceDataByStandard.Remove(StandardIdentifier);
	}
	else
	{
		UserData->ProvenanceDataByStandard.FindOrAdd(StandardIdentifier).Bytes = MoveTemp(*PreviousPayload);
	}
	PreviousPayload.Reset();

	// Nothing reached the .uasset, so putting the payload back is all it takes for disk and memory to agree again. The
	// flag goes back last, because Modify() above set it, and a clean asset left dirty would ask to be saved over
	// nothing.
	UPackage* const Package = ResolvedAsset->GetPackage();
	if (Package)
	{
		Package->SetDirtyFlag(bWasPackageDirty);
	}
}

TOptional<ESignAndEmbedErrorCode> FUnrealAssetProvenanceEmbedder::PrepareHost(UObject& InAsset)
{
	const FString PackagePath = UassetEmbedderDetail::GetPackageFilePath(InAsset);
	if (!UassetEmbedderDetail::ValidateHost(InAsset, PackagePath))
	{
		return ESignAndEmbedErrorCode::IoError;
	}

	return UassetEmbedderDetail::MakePackageWritable(PackagePath);
}

TOptional<ESignAndEmbedErrorCode> FUnrealAssetProvenanceEmbedder::WriteZeroedPayloadAndStagePackage(
	IInterface_AssetUserData& InUserDataOwner, uint64 InRequestedSize
	)
{
	UObject* const ResolvedAsset = Asset.Get();
	UPackage* const Package = ResolvedAsset ? ResolvedAsset->GetPackage() : nullptr;
	if (!Package)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The asset that reserved '%ls' no longer has a package to stage.", *PackagePath);
		return ESignAndEmbedErrorCode::IoError;
	}

	// Read before anything is touched, and only for the first reservation: a replacing one would otherwise record the
	// previous reservation's zeroes as the payload to put back, and the dirty flag it set as the one to restore.
	if (!PreviousPayload.IsSet())
	{
		const UProvenanceAssetUserData* const ExistingUserData = ProvenanceUserDataUtils::FindProvenanceUserData(*ResolvedAsset);
		const FProvenanceDataPayload* const ExistingPayload = ExistingUserData ? ExistingUserData->ProvenanceDataByStandard.Find(StandardIdentifier) : nullptr;
		PreviousPayload = ExistingPayload ? ExistingPayload->Bytes : TArray<uint8>();
		bWasPackageDirty = Package->IsDirty();
	}

	ResolvedAsset->Modify();
	UProvenanceAssetUserData& UserData = ProvenanceUserDataUtils::FindOrAddProvenanceUserData(InUserDataOwner);
	UserData.Modify();
	FProvenanceDataPayload& StoredPayload = UserData.ProvenanceDataByStandard.FindOrAdd(StandardIdentifier);

	const FGuid MarkerGuid = FGuid::NewGuid();
	Marker.Reset();
	Marker.Append(reinterpret_cast<const uint8*>(&MarkerGuid), sizeof(FGuid));

	StoredPayload.Bytes.Reset();
	StoredPayload.Bytes.SetNumZeroed(static_cast<int32>(InRequestedSize));
	FMemory::Memcpy(StoredPayload.Bytes.GetData(), Marker.GetData(), Marker.Num());

	ResolvedAsset->MarkPackageDirty();

	// Recorded before the result is known so that a save which wrote something before failing still has its file taken
	// away rather than left in the staging directory.
	StagingPath = UassetEmbedderDetail::MakeStagingPath(*Package);
	if (!UassetEmbedderDetail::StagePackage(*Package, StagingPath))
	{
		return ESignAndEmbedErrorCode::IoError;
	}

	return {};
}

TOptional<FHostFileInfo> FUnrealAssetProvenanceEmbedder::LocateReservedRegions(uint64 InRequestedSize)
{
	TArray<uint8> PackageBytes;
	if (!FFileHelper::LoadFileToArray(PackageBytes, *StagingPath))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The staged package '%ls' could not be read back to locate the reservation in it.", *StagingPath);
		return {};
	}

	if (!FindPackageRegions(PackageBytes, Marker, static_cast<int64>(InRequestedSize), Regions))
	{
		return {};
	}

	TUniquePtr<IFileHandle> HostHandle(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*StagingPath));
	if (!HostHandle)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The staged package '%ls' could not be opened to be hashed.", *StagingPath);
		Regions = FPackageRegions();
		return {};
	}

	return FHostFileInfo
	{
		InRequestedSize,
		MoveTemp(HostHandle),
		{
			{ static_cast<uint64>(Regions.PayloadOffset), static_cast<uint64>(Regions.PayloadSize) },
			{ static_cast<uint64>(Regions.SavedHashOffset), sizeof(FIoHash) },
		},
		UassetEmbedderDetail::UassetFormat
	};
}

bool FUnrealAssetProvenanceEmbedder::CommitStagedPackage(TConstArrayView<uint8> InProvenanceData)
{
	const TOptional<UassetEmbedderDetail::FCommitTarget> Target = UassetEmbedderDetail::FindCommitTarget(Asset, StandardIdentifier, PackagePath);
	if (!Target)
	{
		return false;
	}

	// The staged package is what was signed and checked, so it replaces the asset's file whole rather than being written
	// into it. This is the first thing to need that file writable; ReserveProvenanceData opened it for edit.
	if (!IFileManager::Get().Move(*PackagePath, *StagingPath))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The signed package could not be moved from '%ls' to '%ls'.", *StagingPath, *PackagePath);
		return false;
	}
	StagingPath.Reset();

	// Modify() keeps undo tracking correct without dirtying the package: a save from here would rewrite the reserved bytes
	// and leave whatever was bound to them describing a package that no longer exists. The region's tail is kept as
	// padding so that a reload agrees with the file byte for byte; nothing reads it back.
	Target->Asset->Modify(/*bAlwaysMarkDirty*/ false);
	Target->UserData->Modify(/*bAlwaysMarkDirty*/ false);
	Target->Payload->Bytes.Reset();
	Target->Payload->Bytes.Append(InProvenanceData.GetData(), InProvenanceData.Num());
	Target->Payload->Bytes.SetNumZeroed(static_cast<int32>(Regions.PayloadSize));

	// Staging kept the package dirty because its file had not been written. It has been now, and what is in memory
	// matches it, so a package left dirty here would invite the save that overwrites the binding.
	UPackage* const Package = Target->Asset->GetPackage();
	if (Package)
	{
		Package->SetDirtyFlag(false);
	}

	Regions = FPackageRegions();
	PreviousPayload.Reset();
	return true;
}

void FUnrealAssetProvenanceEmbedder::DiscardStagedPackage()
{
	if (StagingPath.IsEmpty())
	{
		return;
	}

	if (!IFileManager::Get().Delete(*StagingPath, /*bRequireExists*/ false, /*bEvenIfReadOnly*/ true))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The staged package '%ls' could not be taken away.", *StagingPath);
	}
	StagingPath.Reset();
}
}
