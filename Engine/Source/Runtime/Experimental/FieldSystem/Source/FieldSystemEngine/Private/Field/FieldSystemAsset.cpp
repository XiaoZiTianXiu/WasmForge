// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Field/FieldSystemAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FieldSystemAsset)


/** Serialize */
void UFieldSystem::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	Ar.UsingCustomVersion(FDestructionObjectVersion::GUID);
	if (Ar.CustomVer(FDestructionObjectVersion::GUID) >= FDestructionObjectVersion::FieldsAdded)
	{
		int32 NumCommands = Commands.Num();
		Ar << NumCommands;

		if (Ar.IsLoading())
		{
			Commands.Init(FFieldSystemCommand(), NumCommands);
		}

		for (int i=0;i<NumCommands;i++)
		{
			Commands[i].Serialize(Ar);
		}
	}
}

