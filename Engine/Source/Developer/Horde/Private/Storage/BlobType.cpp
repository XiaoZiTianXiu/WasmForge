// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Storage/BlobType.h"

const FBlobType FBlobType::Leaf(FGuid(0x1080B643, 0x4A4D8015, 0xFBC2BBAD, 0x818D6C58), 1);

FBlobType::FBlobType(const FGuid& InGuid, int InVersion)
	: Guid(InGuid)
	, Version(InVersion)
{ }

bool FBlobType::operator==(const FBlobType& Other) const
{
	return Guid == Other.Guid && Version == Other.Version;
}

bool FBlobType::operator!=(const FBlobType& Other) const
{
	return !operator==(Other);
}