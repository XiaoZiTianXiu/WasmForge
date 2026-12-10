// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"

#include "SkeletonProvider.generated.h"


struct FReferenceSkeleton;

UINTERFACE(MinimalAPI)
class USkeletonProvider : public UInterface
{
	GENERATED_BODY()
};

class ISkeletonProvider
{
	GENERATED_BODY()

public:
	virtual FReferenceSkeleton GetSkeleton() const = 0;
};