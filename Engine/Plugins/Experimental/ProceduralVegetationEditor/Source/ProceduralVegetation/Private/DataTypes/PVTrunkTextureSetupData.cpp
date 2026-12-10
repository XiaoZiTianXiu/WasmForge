// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataTypes/PVTrunkTextureSetupData.h"
#include "Serialization/ArchiveCrc32.h"

bool FPVTrunkTextureSetupInfo::IsOverflowing() const
{
	for (auto Generation : GenerationUVs)
	{
		if (Generation.GetOverflowValue() > 0)
		{
			return true;
		}
	}

	return false;
}

PCG_DEFINE_TYPE_INFO(FPVDataTypeInfoTrunkTextureSetup, UPVTrunkTextureSetupData);

void UPVTrunkTextureSetupData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);
		
	if (bFullDataCrc)
	{
		FString ClassName = StaticClass()->GetPathName();
		Ar << ClassName;
		Ar << TrunkTextureSetupInfo;
	}
	else
	{
		AddUIDToCrc(Ar);
	}
}