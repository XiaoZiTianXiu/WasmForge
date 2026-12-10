// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataLinkInstance.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Object.h"
#include "DataLinkPreviewData.generated.h"

UCLASS()
class UDataLinkPreviewData : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Input Data")
	FDataLinkInstance DataLinkInstance;

	UPROPERTY(VisibleAnywhere, Category="Output Data", meta=(StructTypeConst))
	FInstancedStruct OutputData;
};
