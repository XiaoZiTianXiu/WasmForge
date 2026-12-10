// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GenePool.h"
#include "UObject/NoExportTypes.h"

#include "GenePoolAsset.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogGenePoolAsset, Log, All);

UCLASS(BlueprintType)
class GENESPLICERMODULE_API UGenePoolAsset : public UObject
{
	GENERATED_BODY()
public:
	UGenePoolAsset();

	UFUNCTION(BlueprintCallable, Category = "GeneSplicer")
	int32 GetDNACount() const;

	void SetGenePoolPtr(TSharedPtr<FGenePool> GenePoolPtr);
	const TSharedPtr<FGenePool>& GetGenePoolPtr() const;

	void Serialize(FArchive& Ar) override;

private:
	// Synchronize GenePool updates
	FRWLock GenePoolUpdateLock;
	TSharedPtr<FGenePool> GenePool;
};
