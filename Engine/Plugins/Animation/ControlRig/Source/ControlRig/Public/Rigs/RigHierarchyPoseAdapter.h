// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigHierarchyElements.h"

#define UE_API CONTROLRIG_API

class URigHierarchy;

class FRigHierarchyPoseAdapter : public TSharedFromThis<FRigHierarchyPoseAdapter>
{
public:

	virtual ~FRigHierarchyPoseAdapter() = default;

protected:

	UE_API URigHierarchy* GetHierarchy() const;

	UE_API virtual void PostLinked(URigHierarchy* InHierarchy);
	UE_API virtual void PreUnlinked(URigHierarchy* InHierarchy);
	UE_API virtual void PostUnlinked(URigHierarchy* InHierarchy);
	bool IsLinked() const { return bLinked; }
	UE_API bool IsLinkedTo(const URigHierarchy* InHierarchy) const;
	UE_API virtual bool IsUpdateToDate(const URigHierarchy* InHierarchy) const;

	UE_API TTuple<FRigComputedTransform*, FRigTransformDirtyState*> GetElementTransformStorage(const FRigElementKeyAndIndex& InKeyAndIndex, ERigTransformType::Type InTransformType, ERigTransformStorageType::Type InStorageType) const;

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RelinkTransformStorage(const FRigElementKeyAndIndex& InKeyAndIndex, ERigTransformType::Type InTransformType, ERigTransformStorageType::Type InStorageType, FTransform* InTransformStorage, bool* InDirtyFlagStorage)
	{
		ensureMsgf(false, TEXT("RelinkTransformStorage(FRigElementKeyAndIndex) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RestoreTransformStorage(const FRigElementKeyAndIndex& InKeyAndIndex, ERigTransformType::Type InTransformType, ERigTransformStorageType::Type InStorageType, bool bUpdateElementStorage)
	{
		ensureMsgf(false, TEXT("RestoreTransformStorage(FRigElementKeyAndIndex) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RelinkTransformStorage(const TArrayView<TTuple<FRigElementKeyAndIndex, ERigTransformType::Type, ERigTransformStorageType::Type, FTransform*, bool*>>& InData)
	{
		ensureMsgf(false, TEXT("RelinkTransformStorage(TArrayView) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RestoreTransformStorage(const TArrayView<TTuple<FRigElementKeyAndIndex, ERigTransformType::Type, ERigTransformStorageType::Type>>& InData, bool bUpdateElementStorage)
	{
		ensureMsgf(false, TEXT("RestoreTransformStorage(TArrayView) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RelinkCurveStorage(const FRigElementKeyAndIndex& InKeyAndIndex, float* InCurveStorage)
	{
		ensureMsgf(false, TEXT("RelinkCurveStorage(FRigElementKeyAndIndex) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RestoreCurveStorage(const FRigElementKeyAndIndex& InKeyAndIndex, bool bUpdateElementStorage)
	{
		ensureMsgf(false, TEXT("RestoreCurveStorage(FRigElementKeyAndIndex) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RelinkCurveStorage(const TArrayView<TTuple<FRigElementKeyAndIndex, float*>>& InData)
	{
		ensureMsgf(false, TEXT("RelinkCurveStorage(TArrayView) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool RestoreCurveStorage(const TArrayView<FRigElementKeyAndIndex>& InData, bool bUpdateElementStorage)
	{
		ensureMsgf(false, TEXT("RestoreCurveStorage(TArrayView) is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool SortHierarchyStorage()
	{
		ensureMsgf(false, TEXT("SortHierarchyStorage() is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool ShrinkHierarchyStorage()
	{
		ensureMsgf(false, TEXT("ShrinkHierarchyStorage() is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	UE_DEPRECATED(5.9, "Storage management is now handled internally by URigHierarchy.")
	bool UpdateHierarchyStorage()
	{
		ensureMsgf(false, TEXT("UpdateHierarchyStorage() is deprecated -- storage is now managed internally by URigHierarchy."));
		return false;
	}

	TWeakObjectPtr<URigHierarchy> WeakHierarchy;
	bool bLinked = false;
	uint32 LastStorageLayoutVersion = UINT32_MAX;

	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend class FControlRigHierarchyPoseAdapter;
};

#undef UE_API
