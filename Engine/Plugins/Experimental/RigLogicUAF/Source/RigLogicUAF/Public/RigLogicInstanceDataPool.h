// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigLogicInstanceData.h"
#include "Misc/ScopeRWLock.h"
#include "UObject/ObjectKey.h"

namespace UE::UAF
{
	/**
	 * Shared pool for FRigLogicInstanceData, keyed by skeletal mesh.
	 * All anim ops using the same skeletal mesh share the same rig logic instance data (bone/driver mappings are const after init).
	 * Uses a read-write lock: Concurrent reads are lock-free, writes only lock when a new mesh is first encountered.
	 */
	class FRigLogicInstanceDataPool
	{
	public:
		/**
		 * Get or create rig logic instance data for the given skeletal mesh.
		 * The named set is only used on first access to initialize the bone mappings.
		 * Returns a shared pointer as multiple anim ops share the same data for the same mesh.
		 */
		TSharedPtr<FRigLogicInstanceData> RequestData(const USkeletalMesh* SkeletalMesh, const FNamedSetSchema& NamedSet);

		/** Remove entries for skeletal meshes that are no longer loaded. Call periodically (e.g. on GC). */
		void GarbageCollect();

	private:
		TMap<TObjectKey<const USkeletalMesh>, TSharedPtr<FRigLogicInstanceData>> Pool;
		mutable FRWLock PoolLock;
	};
	
	class FRigLogicInstanceDataPool_DEPRECATED
	{
	public:
		TMap<TWeakObjectPtr<const USkeletalMesh>, TArray<TSharedPtr<FRigLogicInstanceData_DEPRECATED>>> Datas;

		mutable FCriticalSection PoolAccessCriticalSection;

		TSharedPtr<FRigLogicInstanceData_DEPRECATED> RequestData(const UE::UAF::FReferencePose* InReferencePose);
		void FreeData(TWeakObjectPtr<const USkeletalMesh> SkeletalMesh, TSharedPtr<FRigLogicInstanceData_DEPRECATED> InData);

		void GarbageCollect();
		void Log();
	};
} // namespace UE::UAF
