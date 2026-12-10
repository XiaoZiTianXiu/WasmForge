// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_GetPostProcessAnimation.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/PostProcessAnimationAssetUserData.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/AnimNextSkeletalMeshComponentReferenceComponent.h"
#include "UAFLogging.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_GetPostProcessAnimation)

FRigUnit_GetPostProcessAnimation_Execute()
{
	Graph = {};
	bShouldEvaluate = true;
	LODThreshold = -1;

	USkeletalMeshComponent* UsedSkeletalMeshComponent = SkeletalMeshComponent;
	if (!UsedSkeletalMeshComponent)
	{
		const FAnimNextModuleContextData& ModuleContextData = ExecuteContext.GetContextData<FAnimNextModuleContextData>();
		FAnimNextModuleInstance& ModuleInstance = ModuleContextData.GetModuleInstance();
		const FAnimNextSkeletalMeshComponentReferenceComponent& ComponentReference = ModuleInstance.GetOrAddComponent<FAnimNextSkeletalMeshComponentReferenceComponent>();
		UsedSkeletalMeshComponent = ComponentReference.GetComponent();
	}

	if (UsedSkeletalMeshComponent)
	{
		USkeletalMesh* SkeletalMesh = UsedSkeletalMeshComponent->GetSkeletalMeshAsset();
		if (SkeletalMesh)
		{
			UPostProcessAnimationUserAssetData* UserAssetData = Cast<UPostProcessAnimationUserAssetData>(SkeletalMesh->GetAssetUserDataOfClass(UPostProcessAnimationUserAssetData::StaticClass()));
			if (UserAssetData)
			{
				Graph.Asset = UserAssetData->AnimationAsset;
			}

			LODThreshold = SkeletalMesh->GetPostProcessAnimGraphLODThreshold();
			bShouldEvaluate = SkeletalMesh->ShouldEvaluatePostProcessAnimGraph(LODLevel);
		}
	}
	else
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not get post process animation - Skeletal mesh component is not valid."));
	}
}
