// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR
#include "Delegates/Delegate.h"
#include "PoseSearch/PoseSearchDerivedDataKey.h"
#include "TickableEditorObject.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectSaveContext.h"

#define UE_API POSESEARCH_API

class UAnimSequenceBase;
class UPoseSearchDatabase;

namespace UE::PoseSearch
{
	struct FPoseSearchDatabaseAsyncCacheTask;
	class FPoseSearchDatabaseAsyncCacheTasks;

	enum class ERequestAsyncBuildFlag
	{
		NewRequest = 1 << 0,			// generates new key and kick off a task to get updated data (it'll cancel for eventual previous Database request, unless WaitPreviousRequest)
		ContinueRequest = 1 << 1,		// make sure there's associated data to the Database (doesn't have to be up to date)
		WaitForCompletion = 1 << 2,		// wait the termination of the NewRequest or ContinueRequest
	};
	ENUM_CLASS_FLAGS(ERequestAsyncBuildFlag);

	enum class EAsyncBuildIndexResult
	{
		InProgress,						// indexing in progress
		Success,						// the index has been built and the Database updated correctly
		Failed							// indexing failed
	};

	class FAsyncPoseSearchDatabasesManagement : public FTickableGameObject, public FTickableCookObject, public FGCObject
	{
	public:
		static UE_API EAsyncBuildIndexResult RequestAsyncBuildIndex(const UPoseSearchDatabase* Database, ERequestAsyncBuildFlag Flag);

		// Broadcast on the game thread once an indexing task for Database terminates with Success or Failed, whoever requested it
		// (RequestAsyncBuildIndex callers, UPoseSearchDatabase::PostLoad, editor modifications), so project code can react to a
		// pre-existing request without having to kick off its own and WaitForCompletion on it.
		// Cancelled tasks don't broadcast: the next RequestAsyncBuildIndex on that Database starts a new task that will.
		// Database is valid for the duration of the broadcast and its search index is already set on Success.
		// The broadcast happens outside the internal Mutex, so handlers are free to call RequestAsyncBuildIndex or wait on threads that do.
		DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAsyncBuildIndexCompleted, const UPoseSearchDatabase*, EAsyncBuildIndexResult);
		static UE_API FOnAsyncBuildIndexCompleted OnAsyncBuildIndexCompleted;

		/** Adds the packages, other than the Database's own, of every object the Database search index key is composed from. Game thread only. */
		static void GetSearchIndexInputPackages(const UPoseSearchDatabase* Database, TSet<FName>& OutPackageNames);

		static void Clear();

	private:
		FAsyncPoseSearchDatabasesManagement();
		~FAsyncPoseSearchDatabasesManagement();

		static FAsyncPoseSearchDatabasesManagement& Get();
		static EAsyncBuildIndexResult RequestAsyncBuildIndexInternal(const UPoseSearchDatabase* Database, ERequestAsyncBuildFlag Flag);

		void OnObjectModified(UObject* Object);
		void OnObjectTransacted(UObject* Object, const FTransactionObjectEvent& TransactionObjectEvent);
		void OnPackageReloaded(const EPackageReloadPhase InPackageReloadPhase, FPackageReloadedEvent* InPackageReloadedEvent);
		void OnPreObjectPropertyChanged(UObject* InObject, const FEditPropertyChain& InPropertyChain);
		void OnObjectPropertyChanged(UObject* InObject, FPropertyChangedEvent& InPropertyChangedEvent);
		void OnAssetsPreDelete(TArray<UObject*> const& ObjectsForDelete);

		void Shutdown();
		void StartQueuedTasks(int32 MaxActiveTasks);
		void PreModified(UObject* Object, EObjectFlags ObjectFlagsToCheck);
		void PostModified(UObject* Object, EObjectFlags ObjectFlagsToCheck);

		// Begin FTickableGameObject
		virtual void Tick(float DeltaTime) override;
		virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Always; }
		virtual TStatId GetStatId() const override;
		virtual bool IsTickableWhenPaused() const override { return true; }
		virtual bool IsTickableInEditor() const override { return true; }
		// End FTickableGameObject

		// Begin FTickableCookObject
		virtual void TickCook(float DeltaTime, bool bCookCompete) override;
		// End FTickableCookObject

		// Begin FGCObject
		void AddReferencedObjects(FReferenceCollector& Collector) override;
		virtual FString GetReferencerName() const override { return TEXT("FAsyncPoseSearchDatabaseManagement"); }
		// End FGCObject
		
		void CollectDatabasesToSynchronize(UObject* Object);
		void SynchronizeDatabases();
		
		// map of all those databases UAnimSequenceBase(s) that were containing or are containing UAnimNotifyState_PoseSearchBranchIn that requires synchronization
		typedef TMap<TWeakObjectPtr<UPoseSearchDatabase>, TArray<TWeakObjectPtr<UAnimSequenceBase>>> TDatabasesToSynchronize;
		typedef TPair<TWeakObjectPtr<UPoseSearchDatabase>, TArray<TWeakObjectPtr<UAnimSequenceBase>>> TDatabasesToSynchronizePair;
		TDatabasesToSynchronize DatabasesToSynchronize;

		FPoseSearchDatabaseAsyncCacheTasks& Tasks;
		FDelegateHandle OnObjectModifiedHandle;
		FDelegateHandle OnObjectTransactedHandle;
		FDelegateHandle OnPackageReloadedHandle;
		FDelegateHandle OnPreObjectPropertyChangedHandle;
		FDelegateHandle OnObjectPropertyChangedHandle;
		FDelegateHandle OnAssetsPreDeleteHandle;

		// Experimental, this feature might be removed without warning, not for production use
		FPartialKeyHashes PartialKeyHashes;

		static FCriticalSection Mutex;
	};

	// Experimental, this feature might be removed without warning, not for production use
	struct FAsyncPoseSearchDatabasesManagementCache
	{
		UE_API EAsyncBuildIndexResult operator()(const UPoseSearchDatabase* Database, ERequestAsyncBuildFlag RequestAsyncBuildFlag = ERequestAsyncBuildFlag::ContinueRequest);
	private:
		TMap<const UPoseSearchDatabase*, EAsyncBuildIndexResult, TInlineSetAllocator<32>> CachedRequests;
	};
} // namespace UE::PoseSearch

#undef UE_API

#endif // WITH_EDITOR
