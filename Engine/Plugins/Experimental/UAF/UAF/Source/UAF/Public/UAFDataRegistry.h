// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFDataRegistryTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"
#include "Containers/Ticker.h"

#if WITH_EDITOR
#include "Async/SharedMutex.h"

#include <atomic>
#endif

#define UE_API UAF_API

class UObject;
class USkeletalMeshComponent;
class USkeleton;
struct FAnimNextReferencePose;
struct FPropertyChangedEvent;
struct FReferenceSkeleton;

namespace UE::UAF
{

class FAnimNextModuleImpl;

struct FDataHandle;

// Global registry of animation data
// Holds ref counted data that gets released when the last DataHandle of that element goes out of scope
// Public functions can run on any thread, unless the function comment says otherwise.
// Locks guard against data races.
// TODO : Memory management will have to be implemented to avoid fragmentation and performance reasons
class FDataRegistry
{
public:

	// Access the global registry
	static UE_API FDataRegistry* Get();


	// --- Reference Pose Handling ---

	// Generates and registers a reference pose for the SkeletalMesh asset of the SkeletalMeshComponent
	// and modifies it with the additional required bones 
	// or the visibility state of the bones of the SkeletalMeshComponent
	UE_API FDataHandle RegisterReferencePose(USkeletalMeshComponent* SkeletalMeshComponent);

	// Returns a ref counted handle to the refence pose of the given skeletal mesh component
	UE_API FDataHandle GetOrGenerateReferencePose(USkeletalMeshComponent* SkeletalMeshComponent);

	// Removes a previously registered reference pose for the given SkeletalMeshComponent
	UE_API void RemoveReferencePose(USkeletalMeshComponent* SkeletalMeshComponent);
	
	// Generates and registers a reference pose for a SkeletalMesh asset
	UE_API FDataHandle RegisterReferencePose(USkeletalMesh* SkeletalMesh);

	// Returns a ref counted handle to the reference pose of the given skeletal mesh
	UE_API FDataHandle GetOrGenerateReferencePose(USkeletalMesh* SkeletalMesh);

	// Removes a previously registered reference pose for the given SkeletalMesh
	UE_API void RemoveReferencePose(USkeletalMesh* SkeletalMesh);

#if WITH_EDITOR
	/**
	 * Updates in place the reference poses of the skeletons whose hierarchy changed.
	 * Existing handles see the update.
	 * A skeleton that an import reconstructed in place also counts as changed, and the registry subscribes to it again.
	 * The update also registers the hierarchy change delegate with the skeletons of newly tracked poses.
	 * A cache of skeleton bone indices compares FReferencePose::GetSerialNumber() to detect the update.
	 * A pose that no longer matches the bones of its skeletal mesh keeps its old indices, and the registry removes it from its caches.
	 * Call it on the game thread, when no other thread reads reference poses.
	 */
	UE_API void UpdateReferencePosesOfChangedSkeletons();

	/**
	 * Returns the number of reference poses that UpdateReferencePosesOfChangedSkeletons can update.
	 * Tests use it to check that the registry stops tracking a pose before it frees the pose.
	 */
	UE_API int32 GetNumTrackedReferencePoses() const;

	/**
	 * Returns the number of skeletons whose hierarchy GUID the registry compares in UpdateReferencePosesOfChangedSkeletons.
	 * Tests use it to check that the registry drops the collected skeletons.
	 */
	UE_API int32 GetNumSubscribedSkeletons() const;
#endif

	// --- AnimationData Storage / Retrieval  --- 

	// Registers an anim data handle with arbitrary data using an FName
	// Note that AnimDataHandles are refcounted, so this makes them permanent until unregistered
	UE_API void RegisterData(const FName& Id, const FDataHandle& AnimationDataHandle);

	// Unregisters a previously registered anim data handle 
	UE_API void UnregisterData(const FName& Id);

	// Obtains the data hanle for the passed Id, if it exists.
	// If there is no anim data handle registered, the handle IsValid will be false
	UE_API FDataHandle GetRegisteredData(const FName& Id) const;

	
	// --- Supported types registration ---

	// Registers a type and sets the desired preallocation block size
	// If a type is allocated without registering, a default block size of 32 will be used
	template<typename DataType>
	inline void RegisterDataType(int32 AllocationBlockSize)
	{
		RegisterDataType_Impl<DataType>(AllocationBlockSize);
	}

	// --- Persistent Data ---

	// Allocates uninitialized memory for a type (leaving the initialization to the caller)
	// Returns a refcounted animation data handle
	// Allocated memory will be released once the refcount reaches 0
	template<typename DataType>
	FDataHandle PreAllocateMemory(const int32 NumElements)
	{
		FAnimNextParamType ParamType = FAnimNextParamType::GetType<DataType>();

		bool bIsTypeDefValid = false;
		FDataTypeDef TypeDef;
		{
			FRWScopeLock Lock(DataTypeDefsLock, SLT_ReadOnly);
			if (const FDataTypeDef* TypeDefPtr = DataTypeDefs.Find(ParamType))
			{
				bIsTypeDefValid = true;
				TypeDef = *TypeDefPtr;
			}
		}

		if (!bIsTypeDefValid)
		{
			TypeDef = RegisterDataType_Impl<DataType>(DEFAULT_BLOCK_SIZE);
			// TODO : Log if we allocate more than DEFAULT_BLOCK_SIZE elements of that type
		}

		if (ensure(TypeDef.ParamType.IsValid()))
		{
			const int32 ElementSize = TypeDef.ElementSize;
			const int32 ElementAlign = TypeDef.ElementAlign;
			const int32 AlignedSize = Align(ElementSize, ElementAlign);

			const int32 BufferSize = NumElements * AlignedSize;

			uint8* Memory = (uint8*)FMemory::Malloc(BufferSize, TypeDef.ElementAlign);    // TODO : This should come from preallocated chunks, use malloc / free for now

			Private::FAllocatedBlock* AllocatedBlock = new Private::FAllocatedBlock(Memory, NumElements, ParamType); // TODO : avoid memory fragmentation
			AllocatedBlock->AddRef();

			FRWScopeLock Lock(AllocatedBlocksLock, SLT_Write);
			AllocatedBlocks.Add(AllocatedBlock);
			return FDataHandle(AllocatedBlock);
		}

		return FDataHandle();
	}

	// Allocates memory for a type, initialized with the default constructor (with optional passed arguments)
	// Returns a refcounted animation data handle
	// Allocated memory will be released once the refcount reaches 0
	template<typename DataType, typename... ArgTypes>
	FDataHandle AllocateData(const int32 NumElements, ArgTypes&&... Args)
	{
		FDataHandle Handle = PreAllocateMemory<DataType>(NumElements);

		DataType* RetVal = Handle.GetPtr<DataType>();
		for (int i = 0; i < NumElements; i++)
		{
			// perform a placement new per element
			new ((uint8*)&RetVal[i]) DataType(Forward<ArgTypes>(Args)...);
		}

		return Handle;
	}

private:
	typedef void (*DestroyFnSignature)(uint8* TargetBuffer, int32 NumElem);

	static constexpr int32 DEFAULT_BLOCK_SIZE = 32;

	// structure holding each registered type information
	struct FDataTypeDef
	{
		FAnimNextParamType ParamType;
		DestroyFnSignature DestroyTypeFn = nullptr;
		int32 ElementSize = 0;
		int32 ElementAlign = 0;
		int32 AllocationBlockSize = 0;
	};

	struct FReferencePoseData
	{
		FReferencePoseData() = default;
		
		FReferencePoseData(const FDataHandle& InAnimationDataHandle, const FDelegateHandle& InDelegateHandle)
			: AnimationDataHandle(InAnimationDataHandle)
			, DelegateHandle(InDelegateHandle)
		{
		}

		FReferencePoseData(FDataHandle&& InAnimationDataHandle, FDelegateHandle&& InDelegateHandle)
			: AnimationDataHandle(MoveTemp(InAnimationDataHandle))
			, DelegateHandle(MoveTemp(InDelegateHandle))
		{
		}

		FDataHandle AnimationDataHandle;
		FDelegateHandle DelegateHandle;
	};

	// Map holding registered types
	TMap<FAnimNextParamType, FDataTypeDef> DataTypeDefs;
	// Lock for registered types map
	FRWLock DataTypeDefsLock;

	TSet<Private::FAllocatedBlock*> AllocatedBlocks;
	// Lock for allocated blocks
	FRWLock AllocatedBlocksLock;

	// Map holding named data
	TMap <FName, FDataHandle> StoredData;
	mutable FRWLock StoredDataLock;

	// Map holding reference poses for Skeletal Mesh Components
	TMap <TObjectKey<USkeletalMeshComponent>, FReferencePoseData> SkeletalMeshComponentReferencePoses;
	mutable FRWLock SkeletalMeshComponentReferencePosesLock;

	TMap <TObjectKey<USkeletalMesh>, FReferencePoseData> SkeletalMeshReferencePoses;
	mutable FRWLock SkeletalMeshReferencePosesLock;

	// A handle to our ticker when GC runs and we need to clean things up
	FTSTicker::FDelegateHandle GCCleanupTickerHandle;

	// Array of keys to clean up post-GC
	TArray<TObjectKey<USkeletalMeshComponent>> GCComponentKeysToCleanup;
	TArray<TObjectKey<USkeletalMesh>> GCMeshKeysToCleanup;

	// The current index of GC keys to process
	int32 GCComponentKeysProcessedIndex = 0;
	int32 GCMeshKeysProcessedIndex = 0;

#if WITH_EDITOR
	// Each live reference pose.
	// The poses are not owned: a pose leaves the set when its block is freed.
	// The registry tracks the poses instead of the cached map entries, because a system can hold a pose after the cache dropped it.
	TSet<FAnimNextReferencePose*> TrackedReferencePoses;

	// Skeletons with a hierarchy change that the tracked reference poses do not reflect yet.
	TSet<TObjectKey<USkeleton>> SkeletonsPendingUpdate;

	// Skeletons of the tracked reference poses, and the last hierarchy GUID of each skeleton that the registry saw.
	// A skeleton that an import reconstructs in place keeps its key but loses the delegate, so only its new GUID shows the change.
	TMap<TObjectKey<USkeleton>, FGuid> SubscribedSkeletons;

	// Subscribed skeletons that do not have the hierarchy change delegate of the registry yet.
	// UpdateReferencePosesOfChangedSkeletons registers the delegate on the game thread.
	TSet<TObjectKey<USkeleton>> SkeletonsPendingSubscription;

	// Lock for the tracked reference poses and the skeleton containers.
	mutable UE::FSharedMutex TrackedReferencePosesLock;

	// Increments before each removal of the cached poses of a skeletal mesh.
	// A registration compares the value before the generation and under the cache lock, and does not cache a pose generated across a mesh change.
	std::atomic<uint32> SkeletalMeshChangeSerialNumber = 0;

	// Starts to track a registered reference pose, so that it is updated when the hierarchy of its skeleton changes.
	// SkeletonHierarchyGuid is the hierarchy GUID of the skeleton before the generation of the pose.
	// The function can run on any thread, so it only marks a new skeleton for subscription.
	void TrackReferencePose(FAnimNextReferencePose& ReferencePose, const FGuid& SkeletonHierarchyGuid);

	// Removes the cache entries that hold one of the reference poses.
	// Call it without TrackedReferencePosesLock, because a removal can free a pose.
	void RemoveReferencePosesFromCaches(TConstArrayView<const FAnimNextReferencePose*> ReferencePoses);

	// Registers the hierarchy change delegate of the registry with a skeleton.
	// Call it on the game thread, because the registration waits for a broadcast of the skeleton delegate in progress.
	// Call it without TrackedReferencePosesLock, because the handler takes the lock while the skeleton delegate broadcasts.
	void RegisterSkeletonDelegate(USkeleton& Skeleton);

	// Stops tracking a reference pose before its block is freed.
	void UntrackReferencePose(FAnimNextReferencePose* ReferencePose);

	// Called when a skeleton broadcasts a hierarchy change, which the skeleton does on the game thread.
	void OnSkeletonHierarchyChanged(TObjectKey<USkeleton> SkeletonKey);

	// Unregisters from all the skeletons and stops tracking all reference poses.
	void UnregisterSkeletonDelegates();

	// Removes the cached reference poses of a skeletal mesh, for the mesh and for the components that use it.
	// An edit or a reimport rebuilds the LOD bones and the bones of a mesh with no change to its skeleton, and no skeleton delegate reports it.
	// The next request generates a pose from the rebuilt mesh. A system that holds an old pose keeps it alive.
	void RemoveReferencePosesOfSkeletalMesh(const USkeletalMesh& SkeletalMesh);
#endif

	// Registers a type and sets the allocation block size
	template<typename DataType>
	FDataTypeDef RegisterDataType_Impl(int32 AllocationBlockSize)
	{
		FAnimNextParamType ParamType = FAnimNextParamType::GetType<DataType>();
		check(ParamType.IsValid());

		const int32 ElementSize = ParamType.GetSize();
		const int32 ElementAlign = ParamType.GetAlignment();

		// If we use raw types, I need a per element destructor
		DestroyFnSignature DestroyFn = [](uint8* TargetBuffer, int32 NumElem)->void
		{
			const DataType* Ptr = (DataType*)TargetBuffer;
			for (int i = 0; i < NumElem; i++)
			{
				Ptr[i].~DataType();
			}
		};

		{
			FRWScopeLock WriteLock(DataTypeDefsLock, SLT_Write);

			FDataTypeDef* AddedDef = &DataTypeDefs.FindOrAdd(ParamType, { ParamType, DestroyFn, ElementSize, ElementAlign, AllocationBlockSize });
			check(AddedDef->ParamType == ParamType); // check we have not added two different types with the same ID

			return *AddedDef;
		}
	}

	UE_API void OnLODRequiredBonesUpdate(USkeletalMeshComponent* SkeletalMeshComponent, int32 LODLevel, const TArray<FBoneIndexType>& LODRequiredBones);
	
	UE_API void FreeAllocatedBlock(Private::FAllocatedBlock * AllocatedBlock);

	UE_API void ReleaseReferencePoseData();

	static bool GCCleanupTicker(float DeltaTime);
	bool RunGCCleanup(double TimeBudget);

// --- ---
private:
	friend class FAnimNextModuleImpl;
	friend struct FDataHandle;

	// Initialize the global registry
	static UE_API void Init();

	// Shutdown the global registry
	static UE_API void Destroy();

	// Called before engine shutdown to clear internal state while UObjects are still valid
	static void OnPreExit();

	volatile int32 HandleCounter = 0;


private:
	static UE_API void HandlePostGarbageCollect();

#if WITH_EDITOR
	// The editor broadcasts a property change for a skeletal mesh after a synchronous build,
	// and again after an asynchronous build, when the rebuilt data is available.
	static void HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent);
#endif
};

} // namespace UE::UAF

#undef UE_API
