// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_GetActorTransform.h"

#include "Module/AnimNextModuleInstance.h"
#include "UAFLogging.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_GetActorTransform)

FRigUnit_GetActorTransform_Execute()
{
	using namespace UE::UAF;
	const FUAFAssetContextData& AssetContextData = ExecuteContext.GetContextData<FUAFAssetContextData>();
	FUAFAssetInstance& AssetInstance = AssetContextData.GetInstance();
	if (AssetInstance.GetRootInstance() == nullptr)
    {
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not get actor transform - Root module instance is not valid."));
		return;
    }
	const FUAFActorTransformComponent& TransformComponent = AssetInstance.GetRootInstance()->GetOrAddComponent<FUAFActorTransformComponent>();
	Transform = TransformComponent.GetActorTransform();
}
