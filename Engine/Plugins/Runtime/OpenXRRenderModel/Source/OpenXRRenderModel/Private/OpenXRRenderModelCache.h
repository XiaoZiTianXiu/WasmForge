// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "OpenXRRenderModelExt.h"

class UStaticMesh;

struct FOpenXRRenderModelCacheKey
{
	XrPath InteractionProfile;
	XrPath DevicePath;
	// The MC's MotionSource is part of the key because UeOffset is computed against it; a mesh
	// baked for LeftGrip is wrong when re-attached to a MC tracking LeftAim.
	FName  MotionSource;

	bool operator==(const FOpenXRRenderModelCacheKey& Other) const
	{
		return InteractionProfile == Other.InteractionProfile
			&& DevicePath        == Other.DevicePath
			&& MotionSource      == Other.MotionSource;
	}
};

FORCEINLINE uint32 GetTypeHash(const FOpenXRRenderModelCacheKey& K)
{
	// XrPath is a uint64 atom per the OpenXR spec.
	// FName's GetTypeHash is a hidden friend — must be unqualified to trigger ADL.
	return HashCombine(
		HashCombine(
			::GetTypeHash(static_cast<uint64>(K.InteractionProfile)),
			::GetTypeHash(static_cast<uint64>(K.DevicePath))),
		GetTypeHash(K.MotionSource));
}

struct FOpenXRRenderModelCacheValue
{
	TObjectPtr<UStaticMesh> Mesh        = nullptr;
	XrUuid                  CacheId     = {};
	bool                    bIsNegative = false;
};

class FOpenXRRenderModelCache : public FGCObject
{
public:
	void                                Add(const FOpenXRRenderModelCacheKey& Key, FOpenXRRenderModelCacheValue&& Value);
	const FOpenXRRenderModelCacheValue* Find(const FOpenXRRenderModelCacheKey& Key) const;
	int32                               Num() const { return Entries.Num(); }
	int32                               DrainAll();

	virtual void                        AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString                     GetReferencerName() const override { return TEXT("FOpenXRRenderModelCache"); }

private:
	TMap<FOpenXRRenderModelCacheKey, FOpenXRRenderModelCacheValue> Entries;
};
