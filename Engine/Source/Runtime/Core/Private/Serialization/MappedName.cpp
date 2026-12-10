// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Serialization/MappedName.h"

#include "Serialization/Archive.h"
#include "UObject/NameBatchSerialization.h"

FArchive& operator<<(FArchive& Ar, FMappedName& MappedName)
{
	Ar << MappedName.Index << MappedName.Number;

	return Ar;
}

void FNameMap::Load(FArchive& Ar, FMappedName::EType InNameMapType)
{
	NameEntries = LoadNameBatch(Ar);
	NameMapType = InNameMapType;
}
