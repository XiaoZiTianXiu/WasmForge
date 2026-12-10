// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Units/RigDispatchFactory.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigDispatchFactory)

#if WITH_EDITOR

FString FRigDispatchFactory::GetArgumentDefaultValue_NoLock(const FName& InArgumentName, TRigVMTypeIndex InTypeIndex, FRigVMRegistryHandle& InRegistry) const
{
	if(InTypeIndex == InRegistry->GetTypeIndex_NoLock<FEulerTransform>())
	{
		static FString DefaultValueString = GetDefaultValueForStruct(FEulerTransform::Identity);
		return DefaultValueString;
	}
	if(InTypeIndex == InRegistry->GetTypeIndex_NoLock<FRigElementKey>())
	{
		static FString DefaultValueString = GetDefaultValueForStruct(FRigElementKey(NAME_None, ERigElementType::Bone));
		return DefaultValueString;
	}
	return FRigVMDispatchFactory::GetArgumentDefaultValue_NoLock(InArgumentName, InTypeIndex, InRegistry);
}

#endif
