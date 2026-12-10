// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "AnimNextFunctionReference.h"
#include "FunctionReferenceTestTypes.generated.h"

// Holds a function reference in a sub-object of a UAF asset, where the on-load re-stamp walk must find it.
UCLASS()
class UUAFTestFunctionReferenceHolder : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FAnimNextFunctionReference Reference;
};

// A function reference inside an instanced struct, the shape chooser tables store their column and result data in.
USTRUCT()
struct FUAFTestFunctionReferenceCarrier
{
	GENERATED_BODY()

	UPROPERTY()
	FAnimNextFunctionReference Reference;
};

// Creates a UObject when the asset registry queries its tags, as a Control Rig node desc does when it imports its
// value. Callers that query the asset registry must not hold the UObject hash lock (UE-399569).
UCLASS()
class UUAFTestCreateObjectOnTagQueryAsset : public UObject
{
	GENERATED_BODY()

public:
	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

	// Counts the tag queries, so a test can prove that the query ran
	mutable int32 NumObjectsCreated = 0;
};
