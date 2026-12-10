// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Hashing/ActorSnapshotHash.h"

#include "SnapshotCustomVersion.h"

bool FActorSnapshotHash::Serialize(FArchive& Archive)
{
	using namespace UE::LevelSnapshots;
	Archive.UsingCustomVersion(FSnapshotCustomVersion::GUID);

	if (Archive.CustomVer(FSnapshotCustomVersion::GUID) >= FSnapshotCustomVersion::FixActorHashSerialize)
	{
		Archive << MicroSecondsForCrc;
		Archive << MicroSecondsForMD5;
		Archive << Crc32DataLength;
		Archive << MD5DataLength;
		Archive << Crc32;
		Archive << MD5;
		return true;
	}

	// Use tagged property serialization
	return false;
}