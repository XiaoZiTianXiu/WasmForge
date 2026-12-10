// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImportTestFunctions/SkeletonImportTestFunctions.h"
#include "Animation/Skeleton.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SkeletonImportTestFunctions)


UClass* USkeletonImportTestFunctions::GetAssociatedAssetType() const
{
	return USkeleton::StaticClass();
}


FInterchangeTestFunctionResult USkeletonImportTestFunctions::CheckImportedSkeletonCount(const TArray<USkeleton*>& Skeletons, int32 ExpectedNumberOfImportedSkeletons)
{
	FInterchangeTestFunctionResult Result;
	if (Skeletons.Num() != ExpectedNumberOfImportedSkeletons)
	{
		Result.AddError(FString::Printf(TEXT("Expected %d skeleton, imported %d."), ExpectedNumberOfImportedSkeletons, Skeletons.Num()));
	}

	return Result;
}