// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataTypes/PVGrowerParamsData.h"

#include "Serialization/ArchiveCrc32.h"

PCG_DEFINE_TYPE_INFO(FPVDataTypeInfoGrowerParams, UPVGrowerParamsData);

void UPVGrowerParamsData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);

	if (bFullDataCrc)
	{
		FString ClassName = StaticClass()->GetPathName();
		Ar << ClassName;
		Ar << Params;
	}
	else
	{
		AddUIDToCrc(Ar);
	}
}
