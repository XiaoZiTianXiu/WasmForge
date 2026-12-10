// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/TransformProviderData.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "DynamicWindSubsystem.h"
#include "HAL/CriticalSection.h"
#include "Math/Interval.h"
#include "Math/Vector.h"
#include "PrimitiveComponentId.h"
#include "Shared/DynamicWindCommon.h"
#include "Templates/UniquePtr.h"

#include "DynamicWindData.generated.h"

class FInstancedSkinningSceneExtensionProxy;
class UDynamicWindSkeletalData;
class UInstancedSkinnedMeshComponent;
class USkeleton;
class USkinnedAsset;

UCLASS(hidecategories=Object, MinimalAPI, BlueprintType)
class UDynamicWindData : public UTransformProviderData
{
	GENERATED_BODY()

public:
	virtual bool IsEnabled() const override;
	virtual bool IsGpuOnly() const override { return true; }
	virtual const FGuid& GetTransformProviderID() const override;
	virtual uint32 GetUniqueAnimationCount(const USkinnedAsset* SkinnedAsset) const override;
	virtual bool UsesSkeletonBatching() const override;
	virtual bool HasAnimationBounds() const override;
	virtual bool GetAnimationBounds(uint32 AnimationIndex, FRenderBounds& OutBounds) const override;
	virtual uint32 GetSkinningDataOffset(int32 InstanceIndex, const FTransform& ComponentTransform, const FSkinnedMeshInstanceData& InstanceData) const override;
	virtual FTransformProviderRenderProxy* CreateRenderProxy(FInstancedSkinningSceneExtensionProxy* ExtensionProxy) const override;
};

class FDynamicWindDataProxy : public FTransformProviderRenderProxy
{
	friend class UDynamicWindData;

public:
	DYNAMICWIND_API FDynamicWindDataProxy(const UDynamicWindData* InData, FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy, const UDynamicWindSkeletalData* InSkeletalData);

	DYNAMICWIND_API virtual void CreateRenderThreadResources(FSceneInterface& Scene, FRHICommandListBase& RHICmdList) override;
	DYNAMICWIND_API virtual void DestroyRenderThreadResources() override;

private:
	FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy = nullptr;
	const UDynamicWindSkeletalData* SkeletalData = nullptr;
	class FDynamicWindTransformProvider* TransformProvider = nullptr;
	// Committed-slot range [Min = floor/initial, Max = ceiling], from ResolvePoolBounds.
	TInterval<uint32> ActiveInstances = TInterval<uint32>(0, 0);
};