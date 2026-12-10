// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISMPartition/ProceduralISMComponentDescriptor.h"

#include "PCGProceduralISMComponentDescriptor.generated.h"

struct FPCGSoftISMComponentDescriptor;

/** Struct that holds properties that can be used to initialize PCG Procedural ISM Components. */
USTRUCT()
struct FPCGProceduralISMComponentDescriptor : public FProceduralISMComponentDescriptor
{
	GENERATED_BODY()

public:
	PCG_API FPCGProceduralISMComponentDescriptor& operator=(const FPCGSoftISMComponentDescriptor& Other);

	PCG_API bool operator==(const FPCGProceduralISMComponentDescriptor& Other) const;
	bool operator!=(const FPCGProceduralISMComponentDescriptor& Other) const { return !(*this == Other); }

	friend inline uint32 GetTypeHash(const FPCGProceduralISMComponentDescriptor& Key)
	{
		return Key.GetTypeHash();
	}

public:
	UPROPERTY()
	TArray<FName> ComponentTags;
};
