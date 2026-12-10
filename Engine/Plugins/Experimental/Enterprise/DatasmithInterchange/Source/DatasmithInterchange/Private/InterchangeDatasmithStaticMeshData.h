// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DatasmithAdditionalData.h"
#include "DatasmithPayload.h"
#include "Nodes/InterchangeBaseNode.h"

#include "InterchangeDatasmithStaticMeshData.generated.h"

UCLASS()
class UDatasmithInterchangeStaticMeshDataNode : public UInterchangeBaseNode
{
	GENERATED_BODY()

public:
	/**
	*/
	UPROPERTY()
	TMap<FString, TObjectPtr<UDatasmithAdditionalData>> AdditionalDataMap;
};
