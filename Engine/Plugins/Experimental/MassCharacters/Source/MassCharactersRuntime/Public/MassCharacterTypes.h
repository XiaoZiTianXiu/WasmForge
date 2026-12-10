// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "InstanceDataTypes.h"
#include "MassSkinnedMeshRepresentationTypes.h"

#include "MassCharacterTypes.generated.h"

class UTransformProviderData;
class USkinnedAsset;

#define UE_API MASSCHARACTERSRUNTIME_API

UE_API DECLARE_LOG_CATEGORY_EXTERN(LogMassCharacters, Log, All);

namespace UE::Mass::ProcessorGroupNames
{
	const FName CharacterInterpolation = FName(TEXT("CharacterInterpolation"));
	const FName CharacterVisualization = FName(TEXT("CharacterVisualization"));
}

USTRUCT(BlueprintType)
struct FMassCharacterVisualizationKey
{
	GENERATED_BODY()

	FMassCharacterVisualizationKey() = default;

	FMassCharacterVisualizationKey(const UObject* InKeyData)
		: KeyData(InKeyData)
	{
	}

	bool IsValid() const { return KeyData != nullptr; }

	const UObject* GetKeyData() const { return KeyData;	}

	bool operator==(const FMassCharacterVisualizationKey& Other) const
	{
		return KeyData == Other.KeyData;
	}

	bool operator!=(const FMassCharacterVisualizationKey& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FMassCharacterVisualizationKey& In)
	{
		return GetTypeHash(In.KeyData);
	}

private:
	UPROPERTY(Transient)
	TObjectPtr <const UObject> KeyData;
};

UCLASS()
class UMassCharacterISKMDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:

	USkinnedAsset* GetSkinnedAsset() const { return SkinnedAsset; }
	UTransformProviderData* GetTransformProvider() const { return TransformProvider; }
	const FTransform& GetLocalVisualizationTransform() const { return LocalVisualizationTransform; }

private:

	UPROPERTY(EditAnywhere, Category = Visualization)
	TObjectPtr<UTransformProviderData> TransformProvider;

	UPROPERTY(EditAnywhere, Category = Visualization)
	TObjectPtr<USkinnedAsset> SkinnedAsset;

	UPROPERTY(EditAnywhere, Category = Visualization)
	FTransform LocalVisualizationTransform = FTransform(FRotator(0, -90, 0));
};

#undef UE_API
