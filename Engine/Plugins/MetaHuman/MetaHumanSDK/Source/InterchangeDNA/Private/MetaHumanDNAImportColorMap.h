// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"

#include "MetaHumanDNAImportColorMap.generated.h"

USTRUCT(BlueprintType)
struct FMeshVertexColorData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Vertex Colors")
	FString MeshName;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Vertex Colors")
	TArray<FLinearColor> Colors;
};

UCLASS(MinimalAPI, BlueprintType)
class UDNAMeshVertexColorDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Vertex Colors")
	TArray<FMeshVertexColorData> MeshColorEntries;

	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Vertex Colors")
	FLinearColor GetColorByMeshAndIndex(const FString& InMeshName, int32 InVertexId) const
	{
		for (const FMeshVertexColorData& Entry : MeshColorEntries)
		{
			if (Entry.MeshName == InMeshName && Entry.Colors.IsValidIndex(InVertexId))
			{
				return Entry.Colors[InVertexId];
			}
		}

		return FLinearColor(1.0f, 1.0f, 1.0f, 1.0f); // Default white
	}
};
