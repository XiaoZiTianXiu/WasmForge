// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Interface/Asset/UnrealAssetProvenance.h"

#include "LogAssetProvenance.h"
#include "Misc/Attribute.h"
#include "Provenance/Interface/Asset/Token.h"
#include "Provenance/Interface/Asset/UnrealAssetEditScope.h"
#include "Provenance/Interface/Read/IProvenanceReader.h"
#include "Provenance/Interface/Read/IUnrealManifestReader.h"
#include "Provenance/Interface/Write/IManifestBuilder.h"
#include "Provenance/Sensitive/SensitiveSigningSession.h"
#include "Provenance/Sensitive/SensitiveSigningSessionUtils.h"
#include "Provenance/Sensitive/StagedExportFile.h"
#include "Provenance/Signing/SigningSetupWorkflow.h"
#include "Provenance/Utils/ErrorCodeUtils.h"
#include "Sensitivity/Data/UnrealAssetStorageArgs.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"

namespace UE::AssetProvenance::UAssetProvenanceDetail
{
/**
 * Signs InProvenance so that what is captured from it afterwards describes a version that will not move.
 *
 * @param InAssetPath Names the asset in whatever it has to say. Passed in because a stale asset cannot name itself.
 * @return Why it could not be signed, or nothing if it now is.
 */
static TValueOrError<void, FSignUnrealAssetError> SignForCapture(IUnrealAssetProvenance& InProvenance, const FString& InAssetPath)
{
	// Opened and closed here so the edit is over before the caller captures. Nothing is recorded beyond the signature,
	// so there is nothing for closing to save.
	const FUnrealAssetEditScopePtr Edit = InProvenance.TryBeginEdit(EProvenanceEditScopeFlags::None);
	if (!Edit)
	{
		UE_LOGF(LogAssetProvenance, Warning,
			"'%ls' holds changes that have to be signed before it can be used as an ingredient, and it is gone, so it can no longer be signed.",
			*InAssetPath
			);
		return MakeError(ESignUnrealAssetErrorCode::Stale);
	}

	const TValueOrError<FSignAndEmbedReport, FSignUnrealAssetError> Signed = Edit->SignAsset();
	if (Signed.HasError())
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' holds changes that have to be signed before it can be used as an ingredient, and signing it failed. See the log above for the reason.",
			*InAssetPath);
		return MakeError(Signed.GetError());
	}

	// Worth saying plainly: the caller asked to reference this asset, not to change it, and its package has just been
	// rewritten.
	UE_LOGF(LogAssetProvenance, Log, "Signed '%ls' so that it can be referenced as an ingredient.", *InAssetPath);
	return MakeValue();
}

/** Names the asset in the log and broadcasts InOnUnstorable when InError says its sensitive data has nowhere to be stored. */
static void ReportIfNotStorable(ESensitiveSigningError InError, const FString& InAssetPath, const FOnUnstorableSensitiveData& InOnUnstorable)
{
	const TOptional<EUnstorableSensitiveDataOutcome> Outcome = ErrorCodeUtils::ToUnstorableSensitiveDataOutcome(InError);
	if (!Outcome)
	{
		return;
	}

	UE_LOGF(LogAssetProvenance, Warning, "'%ls' was not signed. See the log above.", *InAssetPath);
	InOnUnstorable.Broadcast(FUnstorableSensitiveData{ .Asset = FSoftObjectPath(InAssetPath), .Outcome = *Outcome });
}

/** Names the asset in the log and broadcasts InOnUnstorable when signing left its sensitive data out. Call after signing succeeded. */
static void ReportIfDropped(
	const FSensitiveSigningSession& InSensitiveData, const FString& InAssetPath, const FOnUnstorableSensitiveData& InOnUnstorable
	)
{
	if (!InSensitiveData.HasDroppedData())
	{
		return;
	}

	UE_LOGF(LogAssetProvenance, Warning, "'%ls' was signed without its sensitive provenance data. See the log above.", *InAssetPath);
	InOnUnstorable.Broadcast(FUnstorableSensitiveData{
		.Asset = FSoftObjectPath(InAssetPath),
		.Outcome = EUnstorableSensitiveDataOutcome::Dropped
	});
}

/**
 * Signs an export into a staged file, commits the sensitive data it references, and only then writes InDestination,
 * so the caller's file never references records that were not committed.
 *
 * @param InSignInto Signs the export with the policy it is given into the file it is given.
 */
template<typename ErrorType>
static TValueOrError<void, ErrorType> SignThroughStaging(
	TFunctionRef<TValueOrError<void, ErrorType>(const FSensitiveDataPolicy&, IFileHandle&)> InSignInto,
	FSensitiveSigningSession& InSensitiveData,
	IFileHandle& InDestination
	)
{
	using ErrorCodeType = decltype(ErrorType::ErrorCode);

	const TUniquePtr<FStagedExportFile> Staged = FStagedExportFile::Create();
	if (!Staged)
	{
		return MakeError<ErrorType>(ErrorCodeType::IoError);
	}

	const TValueOrError<void, ErrorType> Signed = InSignInto(InSensitiveData.GetPolicy(), Staged->GetHandle());
	if (Signed.HasError())
	{
		return MakeError(Signed.GetError());
	}

	if (!InSensitiveData.Commit())
	{
		return MakeError<ErrorType>(ErrorCodeType::SensitiveDataStoreFailed);
	}

	if (!Staged->CopyTo(InDestination))
	{
		return MakeError<ErrorType>(ErrorCodeType::IoError);
	}

	return MakeValue();
}

/**
 * Signs an export of InProvenance into InDestination, storing its sensitive data as the project settings say. Stored records
 * are committed before InDestination is written. Unstorable or dropped sensitive data is reported for InAssetPath.
 *
 * @param InSigningSetupWorkflow Sets up signing for InStandardIdentifier, and says whether it works, before anything is stored.
 * @param InToErrorCode Maps why the sensitive data could not be prepared.
 * @param InSignInto Signs the export with the policy it is given into the file it is given.
 */
template<typename ErrorType>
static TValueOrError<void, ErrorType> SignExport(
	const IDataProvenance& InProvenance,
	FSigningSetupWorkflow& InSigningSetupWorkflow,
	FName InStandardIdentifier,
	const FString& InAssetPath,
	const FOnUnstorableSensitiveData& InOnUnstorable,
	decltype(ErrorType::ErrorCode) (*InToErrorCode)(ESensitiveSigningError),
	TFunctionRef<TValueOrError<void, ErrorType>(const FSensitiveDataPolicy&, IFileHandle&)> InSignInto,
	IFileHandle& InDestination
	)
{
	// Checked before the session uploads the sensitive data, so a missing signer costs no upload.
	if (InProvenance.HasSensitiveInfo() && !InSigningSetupWorkflow.PrepareSigning(InStandardIdentifier))
	{
		return MakeError<ErrorType>(decltype(ErrorType::ErrorCode)::SigningNotConfigured);
	}

	const Sensitivity::FUnrealAssetStorageArgs StorageArgs{ .Asset = FSoftObjectPath(InAssetPath) };
	const TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> Session =
		SensitiveSigningSessionUtils::BeginWithProjectSettings(InProvenance, StorageArgs);
	if (Session.HasError())
	{
		ReportIfNotStorable(Session.GetError(), InAssetPath, InOnUnstorable);
		return MakeError<ErrorType>(InToErrorCode(Session.GetError()));
	}

	FSensitiveSigningSession& SensitiveData = *Session.GetValue();
	if (SensitiveData.HasStoredData())
	{
		return SignThroughStaging<ErrorType>(InSignInto, SensitiveData, InDestination);
	}

	TValueOrError<void, ErrorType> Signed = InSignInto(SensitiveData.GetPolicy(), InDestination);
	if (Signed.HasValue())
	{
		ReportIfDropped(SensitiveData, InAssetPath, InOnUnstorable);
	}
	return Signed;
}
}

namespace UE::AssetProvenance
{
FUnrealAssetProvenance::FUnrealAssetProvenance(
	UObject& InOwner,
	FName InStandardIdentifier,
	TUniquePtr<IDataProvenance> InProvenance,
	TSharedRef<FSigningSetupWorkflow> InSigningSetupWorkflow
	)
	: Provenance(MoveTemp(InProvenance))
	, Owner(&InOwner)
	, OwnerPath(InOwner.GetPathName())
	, StandardIdentifier(InStandardIdentifier)
	, SigningSetupWorkflow(MoveTemp(InSigningSetupWorkflow))
	, LivenessToken(MakeShared<UAssetProvenanceDetail::FToken>())
{
	check(Provenance);
}

FUnrealAssetProvenance::~FUnrealAssetProvenance()
{
	ensureMsgf(!ActiveEditScopeData.IsSet(), TEXT("Pending edit is stale. Edits are not designed to outlive the owning provenance data. Clean it up."));
}

const IProvenanceReader& FUnrealAssetProvenance::GetReader() const
{
	return Provenance->Read();
}

const IUnrealManifestReader* FUnrealAssetProvenance::ReadWorkingManifest() const
{
	return Provenance->ReadWorkingManifest();
}

bool FUnrealAssetProvenance::HasUnsignedChanges() const
{
	return Provenance->HasUnsignedChanges();
}

TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientUnrealAssetError> FUnrealAssetProvenance::CaptureAsIngredient(
	ECaptureAsIngredientFlags InFlags
	)
{
	if (HasActiveEditScope())
	{
		return MakeError<FCaptureAsIngredientUnrealAssetError>(ECaptureAsIngredientUnrealAssetErrorCode::EditInProgress);
	}

	// Nothing to do when signing is not allowed: the capture below refuses an asset holding unsigned changes on its own,
	// with the same NeedsManifest it has always answered, so there is no second way to say the same thing.
	const bool bMaySign = EnumHasAnyFlags(InFlags, ECaptureAsIngredientFlags::SignUnsignedChanges);
	if (bMaySign && HasUnsignedChanges())
	{
		const TValueOrError<void, FSignUnrealAssetError> Signed = UAssetProvenanceDetail::SignForCapture(*this, OwnerPath);
		if (Signed.HasError())
		{
			return MakeError<FCaptureAsIngredientUnrealAssetError>(
				ErrorCodeUtils::ToCaptureAsIngredientUnrealAssetErrorCode(Signed.GetError().ErrorCode)
				);
		}
	}

	const TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientError> Captured = Provenance->CaptureAsIngredient();
	if (Captured.HasError())
	{
		return MakeError<FCaptureAsIngredientUnrealAssetError>(
			ErrorCodeUtils::ToCaptureAsIngredientUnrealAssetErrorCode(Captured.GetError().ErrorCode)
			);
	}
	return MakeValue(Captured.GetValue());
}

TValueOrError<void, FSignAndEmbedUnrealAssetError> FUnrealAssetProvenance::SignAndEmbedTo(
	IFileHandle& InSourceFile,
	IFileHandle& InDestinationFile,
	FStringView InFormat)
{
	// Reads the provenance data rather than editing it, so this needs no edit scope and leaves nothing to write back.
	const FSignAndEmbedToOptions Options{ .Flags = ESignManifestFlags::AddConvertedAction };
	const auto SignInto = [this, &InSourceFile, InFormat, &Options](const FSensitiveDataPolicy& InPolicy, IFileHandle& InDestination)
		-> TValueOrError<void, FSignAndEmbedUnrealAssetError>
	{
		const TValueOrError<void, FSignAndEmbedError> Signed = Provenance->SignAndEmbedTo(InSourceFile, InDestination, InFormat, InPolicy, Options);
		if (Signed.HasError())
		{
			return MakeError<FSignAndEmbedUnrealAssetError>(ErrorCodeUtils::ToSignAndEmbedUnrealAssetErrorCode(Signed.GetError().ErrorCode));
		}
		return MakeValue();
	};

	return UAssetProvenanceDetail::SignExport<FSignAndEmbedUnrealAssetError>(
		*Provenance,
		*SigningSetupWorkflow,
		StandardIdentifier,
		OwnerPath,
		OnSensitiveDataUnstorableDelegate,
		&ErrorCodeUtils::ToSignAndEmbedUnrealAssetErrorCode,
		SignInto,
		InDestinationFile
		);
}

TValueOrError<void, FSignToSidecarUnrealAssetError> FUnrealAssetProvenance::SignToSidecar(
	IFileHandle& InContentFile, IFileHandle& OutSidecarFile, FStringView InFormat, const FUnrealAssetSignToSidecarOptions& InOptions
	)
{
	// An open edit may still hold queued moves, or be part way through recording a change, so the manifest is not settled.
	if (HasActiveEditScope())
	{
		return MakeError<FSignToSidecarUnrealAssetError>(ESignToSidecarUnrealAssetErrorCode::EditInProgress);
	}

	// No RollForward, for the same reason as SignAndEmbedTo.
	const bool bAddConvertedAction = EnumHasAnyFlags(InOptions.Flags, EUnrealAssetSignToSidecarFlags::AddConvertedAction);
	const FSignToSidecarOptions Options{ .Flags = bAddConvertedAction ? ESignManifestFlags::AddConvertedAction : ESignManifestFlags::None };
	const auto SignInto = [this, &InContentFile, InFormat, &Options](const FSensitiveDataPolicy& InPolicy, IFileHandle& InSidecar)
		-> TValueOrError<void, FSignToSidecarUnrealAssetError>
	{
		const TValueOrError<void, FSignToSidecarError> Signed = Provenance->SignToSidecar(InContentFile, InSidecar, InFormat, InPolicy, Options);
		if (Signed.HasError())
		{
			return MakeError<FSignToSidecarUnrealAssetError>(ErrorCodeUtils::ToSignToSidecarUnrealAssetErrorCode(Signed.GetError().ErrorCode));
		}
		return MakeValue();
	};

	return UAssetProvenanceDetail::SignExport<FSignToSidecarUnrealAssetError>(
		*Provenance,
		*SigningSetupWorkflow,
		StandardIdentifier,
		OwnerPath,
		OnSensitiveDataUnstorableDelegate,
		&ErrorCodeUtils::ToSignToSidecarUnrealAssetErrorCode,
		SignInto,
		OutSidecarFile
		);
}

FUnrealAssetEditScopePtr FUnrealAssetProvenance::TryBeginEdit(EProvenanceEditScopeFlags InFlags)
{
	if (HasActiveEditScope() || IsStale() 
		// We can extend for concurrency support in future if needed. For now, it's easier & cheaper to force the game thread.
		|| !ensure(IsInGameThread()))
	{
		return nullptr;
	}

	using namespace UAssetProvenanceDetail;

	// Set before the scope exists rather than by the scope, so that there is no moment in which a second call could get
	// one too. Assumes construction below cannot fail - true today, since nothing past this point throws or returns null.
	ActiveEditScopeData.Emplace();

	const TWeakPtr<FToken> WeakToken = LivenessToken;

	TUniquePtr<FUnrealAssetEditScope> Scope = MakeUnique<FUnrealAssetEditScope>(
		TAttribute<IDataProvenance*>::CreateLambda([this, WeakToken]()
		{
			return WeakToken.Pin() ? Provenance.Get() : nullptr;
		}),
		TAttribute<UObject*>::CreateLambda([this, WeakToken]()
		{
			return WeakToken.Pin() ? Owner.Get() : nullptr;
		}),
		TAttribute<FString>::CreateLambda([this, WeakToken]()
		{
			return WeakToken.Pin() ? OwnerPath : FString();
		}),
		StandardIdentifier,
		SigningSetupWorkflow,
		InFlags
		);
	Scope->OnPreSign().AddLambda([this, WeakToken](IManifestBuilder& InBuilder)
	{
		if (WeakToken.Pin())
		{
			FlushPendingMoves(InBuilder);
		}
	});
	Scope->OnSensitiveDataUnstorable().AddLambda([this, WeakToken](const FUnstorableSensitiveData& InUnstorable)
	{
		if (WeakToken.Pin())
		{
			OnSensitiveDataUnstorableDelegate.Broadcast(InUnstorable);
		}
	});
	Scope->OnEditScopeClosed().AddLambda([this, WeakToken](IManifestBuilder& InBuilder)
	{
		if (WeakToken.Pin())
		{
			HandleEditScopeClosed(InBuilder);
		}
	});
	return Scope;
}

ISensitiveDataRetriever& FUnrealAssetProvenance::GetSensitiveDataRetriever(int32 InManifestIndex)
{
	check(IsInGameThread());
	const int32 NumManifests = Provenance->Read().NumManifests();
	checkf(InManifestIndex >= 0 && InManifestIndex < NumManifests, TEXT("Manifest index %d is out of range; '%s' has %d manifests."),
		InManifestIndex, *OwnerPath, NumManifests
		);

	if (NumManifests != RetrieversManifestCount)
	{
		Retrievers.Reset();
		RetrieversManifestCount = NumManifests;
	}

	if (const TUniquePtr<FSensitiveDataRetriever>* const Existing = Retrievers.Find(InManifestIndex))
	{
		return **Existing;
	}

	const TWeakPtr<UAssetProvenanceDetail::FToken> WeakToken = LivenessToken;
	FFindProvenanceReader FindReader = [this, WeakToken, NumManifests]() -> const IProvenanceReader*
	{
		if (!WeakToken.Pin() || IsStale())
		{
			return nullptr;
		}

		const IProvenanceReader& Reader = Provenance->Read();
		return Reader.NumManifests() == NumManifests ? &Reader : nullptr;
	};
	TUniquePtr<FSensitiveDataRetriever> Retriever = MakeUnique<FSensitiveDataRetriever>(MoveTemp(FindReader), InManifestIndex);
	const TUniquePtr<FSensitiveDataRetriever>& Added = Retrievers.Add(InManifestIndex, MoveTemp(Retriever));
	return *Added;
}

void FUnrealAssetProvenance::SetOwner(UObject& InOwner)
{
	Owner = &InOwner;
	OwnerPath = InOwner.GetPathName();
}

void FUnrealAssetProvenance::RequestUpdateAssetPath(const FUnrealAssetInfo& InAssetInfo)
{
	if (ActiveEditScopeData)
	{
		ActiveEditScopeData->PendingMoves.Add(InAssetInfo);
		return;
	}

	Provenance->EditWorkingManifest().UpdateUnrealAssetInfo(InAssetInfo);
}

void FUnrealAssetProvenance::FlushPendingMoves(IManifestBuilder& InBuilder)
{
	if (!ActiveEditScopeData)
	{
		return;
	}

	for (const FUnrealAssetInfo& Move : ActiveEditScopeData->PendingMoves)
	{
		InBuilder.UpdateUnrealAssetInfo(Move);
	}
	ActiveEditScopeData->PendingMoves.Reset();
}

void FUnrealAssetProvenance::HandleEditScopeClosed(IManifestBuilder& InBuilder)
{
	FlushPendingMoves(InBuilder);
	ActiveEditScopeData.Reset();
}
}
