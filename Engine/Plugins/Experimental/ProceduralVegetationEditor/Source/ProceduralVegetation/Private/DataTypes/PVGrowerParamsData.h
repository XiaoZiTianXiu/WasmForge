// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataTypes/PVData.h"
#include "DataTypes/PVGrowerParams.h"
#include "Data/Registry/PCGDataType.h"
#include "PVGrowerParamsData.generated.h"

class FArchiveCrc32;

USTRUCT()
struct FPVDataTypeInfoGrowerParams : public FPCGDataTypeInfo
{
	GENERATED_BODY()

	PCG_DECLARE_TYPE_INFO(PROCEDURALVEGETATION_API);
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class UPVGrowerParamsData : public UPVData
{
	GENERATED_BODY()

public:
	FPVGrowerParams Params;

	//~ Begin UPCGData interface
	PCG_ASSIGN_DEFAULT_TYPE_INFO(FPVDataTypeInfoGrowerParams)
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
	//~ End UPCGData interface
};
