// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/SystemTypes.h"
#include "MuR/ManagedPointer.h"
#include "MuR/Parameters.h"
#include "HAL/CriticalSection.h"
#include "Tasks/Task.h"
#include "UObject/SoftObjectPtr.h"

#define UE_API MUTABLERUNTIME_API

namespace UE::Tasks
{
	class FTaskEvent;	
}

namespace UE::Mutable::Private
{
	class FLOD;
	class FMesh;
	class FSkeletalMesh;
	class FAnimClass;
	class FMaterial;
	class FLayout;
	class FExtensionData;
	class FInstance;
	class String;

	struct FPrimitiveExpr;
	
	namespace ProgramCacheInternals
	{
		struct FProgramCacheInternals;
	}

	class FProgramCache
	{
		static constexpr uint32 InternalsAlign = 8;
		static constexpr uint32 InternalsSize  = 1312;

		struct alignas(InternalsAlign) FInternalsStorage
		{
			uint8 Data[InternalsSize];
		} InternalsStorage;

		ProgramCacheInternals::FProgramCacheInternals* GetInternals() const;

		/** Passthrough object loads requested by any run using this cache. Cached results hold the futures of those
		 * loads, so they must be tracked here and not per run. Guarded by PendingLoadsLock. */
		TArray<UE::Tasks::FTask> PendingLoads;
		FCriticalSection PendingLoadsLock;

	public:

		enum class EClearFlags
		{
			None       = 0,
			
			FreeMemory = 1 << 0,

			Locked    = 1 << 1,
			Unlocked  = 1 << 2,
			Full      = Locked | Unlocked,

			ImageDesc = 1 << 3,
			Void      = 1 << 4,
			
			ForceClearMarkedToKeep = 1 << 5,
		};

		enum class EAcquireSetResult : uint8
		{
			Success = 0,
			Failure,
			Abort,
		};

		FProgramCache();

		FProgramCache(const FProgramCache&) = delete;
		FProgramCache(FProgramCache&&) = delete;
		
		~FProgramCache();
		
		FProgramCache& operator=(const FProgramCache&) = delete;
		FProgramCache& operator=(FProgramCache&&) = delete;

		/** Clear cache. */
		UE_API void Clear(EClearFlags Flags);
		
		bool IsSet(FCacheAddress Address);
		void UpdateHitCount(FCacheAddress Address, int8 Differential);
		void LockAddress(FCacheAddress Address);
		void MarkAddressToKeep(FCacheAddress Address);
		void SetAborted(FCacheAddress Address);
		bool IsAborted(FCacheAddress Address);

		[[nodiscard]] UE_API bool GetBoolIfSet(FCacheAddress Address, bool& bOutValue);
		[[nodiscard]] UE_API bool GetMaterialIfSet(FCacheAddress Address, TManagedPtr<const FMaterial>& OutValue);

		/** Read the object future without consuming the result, so that a later stage of the same op can still load it. */
		[[nodiscard]] UE_API bool GetObjectFutureIfSet(FCacheAddress Address, UE::Tasks::TTask<TStrongObjectPtr<UObject>>& OutValue);

		[[nodiscard]] UE_API bool LoadBool(FCacheAddress Address);
		[[nodiscard]] UE_API float LoadScalar(FCacheAddress Address);
		[[nodiscard]] UE_API int32 LoadInt(FCacheAddress Address);
		[[nodiscard]] UE_API FVector4f LoadColor(FCacheAddress Address);
		[[nodiscard]] UE_API FMatrix44f LoadMatrix(FCacheAddress Address);
		[[nodiscard]] UE_API FProjector LoadProjector(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FInstance> LoadInstance(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FImage> LoadImage(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FMesh> LoadMesh(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FLOD> LoadLOD(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FSkeletalMesh> LoadSkeletalMesh(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FAnimClass> LoadAnimClass(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FMaterial> LoadMaterial(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FLayout> LoadLayout(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const String> LoadString(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FExtensionData> LoadExtensionData(FCacheAddress Address);	
		[[nodiscard]] UE_API TManagedPtr<const FInstancedStruct> LoadInstancedStruct(FCacheAddress Address);
		[[nodiscard]] UE_API TManagedPtr<const FPrimitiveExpr> LoadPrimitiveExpr(FCacheAddress Address);
		/** Future of the loaded object. Always valid: a null object is GetNullObjectFuture(). */
		[[nodiscard]] UE_API UE::Tasks::TTask<TStrongObjectPtr<UObject>> LoadObjectFuture(FCacheAddress Address);
		[[nodiscard]] UE_API TSoftObjectPtr<UObject> LoadSoftObject(FCacheAddress Address);
		[[nodiscard]] UE_API FExtendedImageDesc LoadImageDesc(FCacheAddress Address);
		UE_API void LoadVoid(FCacheAddress Address);
	
		UE_API void StoreBool(FCacheAddress Address, bool Value);
		UE_API void StoreInt(FCacheAddress Address, int32 Value);
		UE_API void StoreScalar(FCacheAddress Address, float Value);
		UE_API void StoreColor(FCacheAddress Address, const FVector4f& Value);
		UE_API void StoreMatrix(FCacheAddress Address, const FMatrix44f& Value);
		UE_API void StoreMaterial(FCacheAddress Address, const TManagedPtr<const FMaterial>& Value);	
		UE_API void StoreProjector(FCacheAddress Address, const FProjector& Value);	
		UE_API void StoreInstancedStruct(FCacheAddress Address, const TManagedPtr<const FInstancedStruct>& Value);		
		UE_API void StoreImage(FCacheAddress Address, const TManagedPtr<const FImage>& Value);
		UE_API void StoreMesh(FCacheAddress Address, const TManagedPtr<const FMesh>& Value);
		UE_API void StoreLOD(FCacheAddress Address, const TManagedPtr<const FLOD>& Value);
		UE_API void StoreSkeletalMesh(FCacheAddress Address, const TManagedPtr<const FSkeletalMesh>& Value);
		UE_API void StoreAnimClass(FCacheAddress Address, const TManagedPtr<const FAnimClass>& Value);
		UE_API void StoreLayout(FCacheAddress Address, const TManagedPtr<const FLayout>& Value);
		UE_API void StoreString(FCacheAddress Address, const TManagedPtr<const String>& Value);
		UE_API void StoreInstance(FCacheAddress Address, const TManagedPtr<const FInstance>& Value);
		UE_API void StoreExtensionData(FCacheAddress Address, const TManagedPtr<const FExtensionData>& Value);
		UE_API void StorePrimitiveExpr(FCacheAddress Address, const TManagedPtr<const FPrimitiveExpr>& Value);
		/** Value must be valid. Store GetNullObjectFuture() for a null object. */
		UE_API void StoreObjectFuture(FCacheAddress Address, const UE::Tasks::TTask<TStrongObjectPtr<UObject>>& Value);

		/** Completed future without an object, shared by every null object: an unset or invalid soft object, or a missing branch. A failed load is a different, also completed, future. */
		[[nodiscard]] UE_API static const UE::Tasks::TTask<TStrongObjectPtr<UObject>>& GetNullObjectFuture();
		UE_API void StoreSoftObject(FCacheAddress Address, const TSoftObjectPtr<UObject>& Value);
		UE_API void StoreImageDesc(FCacheAddress Address, const FExtendedImageDesc& Value);
		UE_API void StoreVoid(FCacheAddress Address);

		SSIZE_T TryFreeWeakMemory(SSIZE_T NumBytesToFree);
		
		[[nodiscard]] EAcquireSetResult TryAcquireCachedResultSet(TConstArrayView<FCacheAddress> AddressSet);
		[[nodiscard]] bool TryAcquireCachedResult(FCacheAddress Address);
		
		/** 
		 * Tries to acquire any weak result. Returns if the operation needs to schedule.
		 *
		 * If the result is true, it is mandatory to to execute the operation at some point,
		 * otherwise other accesses to the same address will never complete.
		 */
		[[nodiscard]] bool AcquireCachedResultForScheduling(FCacheAddress Address);

		/**
		 * Check if all HitCount are zero. This is only for debug purposes.
		 */
		[[nodiscard]] bool CheckHitCountsCleared() const;

		/**
		 * Count number of bytes in the caches. This is only for debug purposes.
		 *
		 * Returns the number of internals and external bytes used by the caches.
		 */
		[[nodiscard]] SSIZE_T CountBytes() const;

		/**
		 * Register a WaitEvent that will be triggered by the next TriggerWaitEvents(). An event registered after a trigger
		 * is not signaled by it, so callers must register before checking the condition they wait for.
		 */
		Tasks::FTaskEvent RegisterWaitEvent(const TCHAR* DebugName);

		/**
		 * Trigger registered WaitEvents.
		 */
		void TriggerWaitEvents();

		/**
		 * Record a passthrough object load so that consumers of cached results can wait for it. Thread safe.
		 */
		UE_API void AddPendingLoad(const UE::Tasks::FTask& Load);

		/**
		 * Return the recorded passthrough object loads that are not completed yet. Thread safe.
		 */
		[[nodiscard]] UE_API TArray<UE::Tasks::FTask> GetPendingLoads();

	};
	
	ENUM_CLASS_FLAGS(FProgramCache::EClearFlags);
}

#undef UE_API
