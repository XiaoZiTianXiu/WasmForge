// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Interface/Asset/UnrealAssetProvenanceManager.h"

#include "Interfaces/Interface_AssetUserData.h"
#include "LogAssetProvenance.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Optional.h"
#include "Provenance/Interface/Asset/UnrealAssetProvenance.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/ProvenanceUserDataUtils.h"
#include "Provenance/Storage/UAssetProvenanceStorage.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/PackageReload.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AssetProvenance::AccessDetail
{
using FProvenanceMap = TMap<FObjectKey, TSharedRef<FUnrealAssetProvenance>>;

/**
 * @return The entry for InPackageKey that is still worth answering with, or null if there is none.
 *
 * Drops a stale entry on the way: its asset died without the sweep having run yet, so whatever is asking now is a
 * different object and deserves a fresh read rather than the dead one's history.
 */
static TSharedPtr<FUnrealAssetProvenance> FindLive(FProvenanceMap& InOutMap, FObjectKey InPackageKey, const FUnrealAssetProvenanceManager& InManager)
{
	const TSharedRef<FUnrealAssetProvenance>* const Cached = InOutMap.Find(InPackageKey);
	if (!Cached)
	{
		return nullptr;
	}

	if (!(*Cached)->IsStale())
	{
		return *Cached;
	}

	(*Cached)->OnSensitiveDataUnstorable().RemoveAll(&InManager);
	InOutMap.Remove(InPackageKey);
	return nullptr;
}

/** Takes ownership of provenance data and makes it the one instance for InAsset's package. */
static TSharedRef<FUnrealAssetProvenance> AddEntry(
	FProvenanceMap& InOutMap,
	FObjectKey InPackageKey,
	UObject& InAsset,
	FName InStandardIdentifier,
	TUniquePtr<IDataProvenance> InProvenance,
	const TSharedRef<FSigningSetupWorkflow>& InSigningSetupWorkflow)
{
	const TSharedRef<FUnrealAssetProvenance> Entry = MakeShared<FUnrealAssetProvenance>(
		InAsset, InStandardIdentifier, MoveTemp(InProvenance), InSigningSetupWorkflow
		);
	InOutMap.Add(InPackageKey, Entry);
	return Entry;
}

/** @return Why provenance data must not be attached, given what the asset already has, or unset if it may be. */
static TOptional<EAttachProvenanceErrorCode> ToAttachRefusal(
	const TValueOrError<TSharedRef<IUnrealAssetProvenance>, FFindProvenanceError>& InExisting)
{
	if (InExisting.HasValue())
	{
		return EAttachProvenanceErrorCode::AlreadyHasProvenance;
	}

	static_assert(static_cast<int32>(EFindProvenanceErrorCode::Count) == 3, "Say what a newly added lookup failure means for an attach.");
	switch (InExisting.GetError().ErrorCode)
	{
	case EFindProvenanceErrorCode::NoProvenance:
		return {};
	case EFindProvenanceErrorCode::OwnedByAnotherObject:
		return EAttachProvenanceErrorCode::OwnedByAnotherObject;
	case EFindProvenanceErrorCode::GenericError:
		return EAttachProvenanceErrorCode::GenericError;
	default:
		checkNoEntry();
		return EAttachProvenanceErrorCode::GenericError;
	}
}

/**
 * @param InCached The live entry for InPackage, or null if there is none.
 * @return Why InAsset's provenance data must not be removed, or unset if it may be.
 */
static TOptional<ERemoveProvenanceErrorCode> ShouldRefuseRemoval(
	const FUnrealAssetProvenance* InCached, const UPackage& InPackage, const UObject& InAsset
	)
{
	const UObject* const Owner = InCached ? InCached->GetOwner() : ProvenanceUserDataUtils::FindProvenanceUserDataOwner(InPackage);
	if (Owner && Owner != &InAsset)
	{
		return ERemoveProvenanceErrorCode::OwnedByAnotherObject;
	}

	if (InCached && InCached->HasActiveEditScope())
	{
		return ERemoveProvenanceErrorCode::EditInProgress;
	}

	return {};
}

/** Moves the entry for an asset that was renamed, so that its provenance follows it and records where it went. */
static void FollowRenamedObject(FProvenanceMap& InOutMap, UObject& InObject, UObject* InOldOuter)
{
	// This fires for every rename in the editor, so the cheapest checks come first.
	const UPackage* const OldPackage = InOldOuter ? InOldOuter->GetPackage() : nullptr;
	UPackage* const NewPackage = InObject.GetPackage();
	if (!OldPackage || !NewPackage)
	{
		return;
	}

	const FObjectKey OldKey(OldPackage);
	const TSharedRef<FUnrealAssetProvenance>* const Found = InOutMap.Find(OldKey);
	if (!Found || (*Found)->GetOwner() != &InObject)
	{
		return;
	}

	// Copied out before the map is touched below, which would invalidate the pointer.
	const TSharedRef<FUnrealAssetProvenance> Entry = *Found;
	Entry->SetOwner(InObject);

	// So that the next signature names the asset where it is now rather than where it was. Lives in memory until
	// somebody saves, which is the same deal as reconciling the path on load - or, if an edit is already open on this
	// asset, waits for that edit's own tracked manifest to reconcile it instead. @see FUnrealAssetProvenance::RequestUpdateAssetPath.
	FUnrealAssetInfo AssetInfo;
	AssetInfo.AssetPath = FSoftObjectPath(&InObject);
	Entry->RequestUpdateAssetPath(AssetInfo);

	const FObjectKey NewKey(NewPackage);
	if (NewKey == OldKey)
	{
		return;
	}

	InOutMap.Remove(OldKey);
	InOutMap.Add(NewKey, Entry);
}

/** Drops the entry for a package whose objects are about to be replaced by the ones just read from disk. */
static void DropReloadedPackage(FProvenanceMap& InOutMap, const FPackageReloadedEvent& InEvent, const FUnrealAssetProvenanceManager& InManager)
{
	const FObjectKey OldKey(InEvent.GetOldPackage());
	const TSharedRef<FUnrealAssetProvenance>* const Found = InOutMap.Find(OldKey);
	if (!Found)
	{
		return;
	}

	// Dropped rather than repointed at the reloaded object: what came off disk is a different version of the asset, so
	// the instance held here describes one that no longer exists. The next lookup reads the new one.
	(*Found)->MarkStale();
	(*Found)->OnSensitiveDataUnstorable().RemoveAll(&InManager);
	InOutMap.Remove(OldKey);
}

/** @return Whether anything is still editing provenance data, which is what makes tearing this down unsafe. */
static bool HasOpenEdit(const FProvenanceMap& InMap)
{
	for (const TPair<FObjectKey, TSharedRef<FUnrealAssetProvenance>>& Pair : InMap)
	{
		if (Pair.Value->HasActiveEditScope())
		{
			return true;
		}
	}

	return false;
}

/** Unbinds and drops every entry. Entries still held elsewhere are marked stale so they no longer write back to their asset. */
static void ReleaseAll(FProvenanceMap& InOutMap, const FUnrealAssetProvenanceManager& InManager)
{
	ensureMsgf(!HasOpenEdit(InOutMap),
		TEXT("An asset's provenance is still being edited while the module that owns it is going away. ")
		TEXT("Closing that edit would write through a dead module.")
		);

	for (const TPair<FObjectKey, TSharedRef<FUnrealAssetProvenance>>& Pair : InOutMap)
	{
		Pair.Value->OnSensitiveDataUnstorable().RemoveAll(&InManager);
		Pair.Value->MarkStale();
	}
	InOutMap.Empty();
}
}

namespace UE::AssetProvenance
{
FUnrealAssetProvenanceManager::FUnrealAssetProvenanceManager(TSharedRef<FSigningSetupWorkflow> InSigningSetupWorkflow)
	: SigningSetupWorkflow(MoveTemp(InSigningSetupWorkflow))
{
	FCoreUObjectDelegates::OnObjectRenamed.AddRaw(this, &FUnrealAssetProvenanceManager::OnObjectRenamed);
	FCoreUObjectDelegates::OnPackageReloaded.AddRaw(this, &FUnrealAssetProvenanceManager::OnPackageReloaded);
	FCoreUObjectDelegates::GetPostGarbageCollect().AddRaw(this, &FUnrealAssetProvenanceManager::OnPostGarbageCollect);
	FCoreDelegates::OnPreExit.AddRaw(this, &FUnrealAssetProvenanceManager::OnPreExit);
}

FUnrealAssetProvenanceManager::~FUnrealAssetProvenanceManager()
{
	FCoreUObjectDelegates::OnObjectRenamed.RemoveAll(this);
	FCoreUObjectDelegates::OnPackageReloaded.RemoveAll(this);
	FCoreUObjectDelegates::GetPostGarbageCollect().RemoveAll(this);
	FCoreDelegates::OnPreExit.RemoveAll(this);

	// Callers may still hold entries, and a signing call on one would otherwise reach this destroyed manager.
	AccessDetail::ReleaseAll(ProvenanceByPackage, *this);
}

TValueOrError<TSharedRef<IUnrealAssetProvenance>, FFindProvenanceError> FUnrealAssetProvenanceManager::FindProvenance(UObject& InAsset)
{
	const UPackage* const Package = InAsset.GetPackage();
	if (!Package)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' has no package, so it can carry no provenance data.", *InAsset.GetPathName());
		return MakeError<FFindProvenanceError>(EFindProvenanceErrorCode::GenericError);
	}

	const FObjectKey PackageKey(Package);
	const TSharedPtr<FUnrealAssetProvenance> Cached = AccessDetail::FindLive(ProvenanceByPackage, PackageKey, *this);
	if (Cached)
	{
		if (Cached->GetOwner() != &InAsset)
		{
			return MakeError<FFindProvenanceError>(EFindProvenanceErrorCode::OwnedByAnotherObject);
		}

		return MakeValue(StaticCastSharedRef<IUnrealAssetProvenance>(Cached.ToSharedRef()));
	}

	// Asked of the package, not of InAsset: with nothing cached, reading only InAsset's own user data would answer
	// NoProvenance for an asset whose package already has an owner, and the caller would go on to attach a second one.
	const UObject* const UserDataOwner = ProvenanceUserDataUtils::FindProvenanceUserDataOwner(*Package);
	if (!UserDataOwner)
	{
		return MakeError<FFindProvenanceError>(EFindProvenanceErrorCode::NoProvenance);
	}
	if (UserDataOwner != &InAsset)
	{
		return MakeError<FFindProvenanceError>(EFindProvenanceErrorCode::OwnedByAnotherObject);
	}

	TValueOrError<UAssetProvenanceStorage::FLoadedProvenance, FFindProvenanceError> Loaded = UAssetProvenanceStorage::LoadProvenanceFromAsset(
		InAsset
		);
	if (Loaded.HasError())
	{
		return MakeError<FFindProvenanceError>(Loaded.GetError().ErrorCode);
	}

	UAssetProvenanceStorage::FLoadedProvenance Found = Loaded.StealValue();

	// Reconciled once here rather than on every lookup: a rename that happened while the asset was unloaded is noticed
	// the first time anything asks, and there is no second read to notice it again on.
	UAssetProvenanceStorage::RecordAssetPath(InAsset, *Found.Provenance);

	const TSharedRef<FUnrealAssetProvenance> Entry = AccessDetail::AddEntry(
		ProvenanceByPackage, PackageKey, InAsset, Found.Identifier, MoveTemp(Found.Provenance), SigningSetupWorkflow
		);
	Entry->OnSensitiveDataUnstorable().AddRaw(this, &FUnrealAssetProvenanceManager::HandleSensitiveDataUnstorable);
	return MakeValue(StaticCastSharedRef<IUnrealAssetProvenance>(Entry));
}

TValueOrError<TSharedRef<IUnrealAssetProvenance>, FAttachProvenanceError> FUnrealAssetProvenanceManager::AttachToUObject(
	UObject& InAsset,
	const FProvenanceStandardRef& InStandard,
	TUniquePtr<IDataProvenance> InProvenance,
	EProvenanceSaveFlags InFlags)
{
	const UPackage* const Package = InAsset.GetPackage();
	if (!InProvenance || !Package)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' cannot be given provenance data: there is either no data to give it or no package to store it in.",
			*InAsset.GetPathName());
		return MakeError<FAttachProvenanceError>(EAttachProvenanceErrorCode::GenericError);
	}

	if (!Cast<IInterface_AssetUserData>(&InAsset))
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' is a %ls, which does not support asset user data, so provenance data cannot be attached to it.",
			*InAsset.GetPathName(), *InAsset.GetClass()->GetName());
		return MakeError<FAttachProvenanceError>(EAttachProvenanceErrorCode::NotUserDataOwner);
	}

	// Asked rather than assumed: an asset that already has a history must not be given a second one, and the same answer
	// says whether some other object in the package is the one that owns it.
	const TValueOrError<TSharedRef<IUnrealAssetProvenance>, FFindProvenanceError> Existing = FindProvenance(InAsset);
	const TOptional<EAttachProvenanceErrorCode> Refusal = AccessDetail::ToAttachRefusal(Existing);
	if (Refusal)
	{
		return MakeError<FAttachProvenanceError>(*Refusal);
	}

	if (!UAssetProvenanceStorage::SaveProvenanceToAsset(InAsset, InStandard.Identifier, *InProvenance, InFlags))
	{
		// Not a failure to attach: the data is on the asset either way, and what went wrong is writing its package, which
		// the user can retry by saving.
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' now carries provenance data, but its package could not be written. See the log above for the reason.",
			*InAsset.GetPathName());
	}

	const TSharedRef<FUnrealAssetProvenance> Entry = AccessDetail::AddEntry(
		ProvenanceByPackage, FObjectKey(Package), InAsset, InStandard.Identifier, MoveTemp(InProvenance), SigningSetupWorkflow
		);
	Entry->OnSensitiveDataUnstorable().AddRaw(this, &FUnrealAssetProvenanceManager::HandleSensitiveDataUnstorable);
	return MakeValue(StaticCastSharedRef<IUnrealAssetProvenance>(Entry));
}

TValueOrError<void, FRemoveProvenanceError> FUnrealAssetProvenanceManager::RemoveProvenance(UObject& InAsset, EProvenanceSaveFlags InFlags)
{
	const UPackage* const Package = InAsset.GetPackage();
	if (!Package)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' has no package, so there is no provenance data to remove from it.", *InAsset.GetPathName());
		return MakeError<FRemoveProvenanceError>(ERemoveProvenanceErrorCode::GenericError);
	}

	const FObjectKey PackageKey(Package);
	const TSharedPtr<FUnrealAssetProvenance> Cached = AccessDetail::FindLive(ProvenanceByPackage, PackageKey, *this);
	if (const TOptional<ERemoveProvenanceErrorCode> Refusal = AccessDetail::ShouldRefuseRemoval(Cached.Get(), *Package, InAsset))
	{
		return MakeError<FRemoveProvenanceError>(*Refusal);
	}

	if (Cached)
	{
		// Dropped even when the asset no longer carries the data: a factory that recreates an asset in place resets its
		// user data while this entry still points at the same object.
		Cached->MarkStale();
		Cached->OnSensitiveDataUnstorable().RemoveAll(this);
		ProvenanceByPackage.Remove(PackageKey);
	}

	if (!UAssetProvenanceStorage::RemoveProvenanceFromAsset(InAsset, InFlags))
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' no longer carries provenance data, but its package could not be written. See the log above.",
			*InAsset.GetPathName()
			);
	}

	return MakeValue();
}

void FUnrealAssetProvenanceManager::AddReferencedObjects(FReferenceCollector& InCollector)
{
	for (const TPair<FObjectKey, TSharedRef<FUnrealAssetProvenance>>& Pair : ProvenanceByPackage)
	{
		// Only the assets being edited. Reporting every owner would keep every asset anything ever read provenance from
		// loaded for the rest of the session; reporting none would lose an edit to a collection that ran while it was open.
		TObjectPtr<UObject> Owner = Pair.Value->HasActiveEditScope() ? Pair.Value->GetOwner() : nullptr;
		if (Owner)
		{
			// The collector may repoint what it is handed, and this local throws that away - which is right here: the entry
			// tracks its owner through a TWeakObjectPtr, which follows the same move on its own.
			InCollector.AddReferencedObject(Owner);
		}
	}
}

FString FUnrealAssetProvenanceManager::GetReferencerName() const
{
	return TEXT("UE::AssetProvenance::FUnrealAssetProvenanceManager");
}

void FUnrealAssetProvenanceManager::OnObjectRenamed(UObject* InObject, UObject* InOldOuter, FName InOldName)
{
	if (InObject && !ProvenanceByPackage.IsEmpty())
	{
		AccessDetail::FollowRenamedObject(ProvenanceByPackage, *InObject, InOldOuter);
	}
}

void FUnrealAssetProvenanceManager::OnPackageReloaded(EPackageReloadPhase InPhase, FPackageReloadedEvent* InEvent)
{
	// PrePackageFixup because this is exactly the "drop what references the old objects" the phase is for, and it runs
	// before anything tries to repoint what is held here.
	if (InPhase == EPackageReloadPhase::PrePackageFixup && InEvent)
	{
		AccessDetail::DropReloadedPackage(ProvenanceByPackage, *InEvent, *this);
	}
}

void FUnrealAssetProvenanceManager::OnPostGarbageCollect()
{
	for (TMap<FObjectKey, TSharedRef<FUnrealAssetProvenance>>::TIterator It(ProvenanceByPackage); It; ++It)
	{
		// An entry with an open edit cannot be here: AddReferencedObjects keeps its asset alive for as long as the edit is.
		if (It.Value()->IsStale())
		{
			It.Value()->OnSensitiveDataUnstorable().RemoveAll(this);
			It.RemoveCurrent();
		}
	}
}

void FUnrealAssetProvenanceManager::OnPreExit()
{
	// Must run before the exit purge, not at module shutdown: recorded actions hold native UScriptStructs that the purge
	// frees, and destroying an entry after that reads freed memory.
	AccessDetail::ReleaseAll(ProvenanceByPackage, *this);
}

void FUnrealAssetProvenanceManager::HandleSensitiveDataUnstorable(const FUnstorableSensitiveData& InUnstorable)
{
	OnSensitiveDataUnstorableDelegate.Broadcast(InUnstorable);
}
}
