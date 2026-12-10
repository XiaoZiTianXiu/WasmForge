// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Serialization/FileRegions.h"
#include "Serialization/LargeMemoryWriter.h"

template<typename ArchiveType>
class TFileRegionArchive
	: public ArchiveType
{
public:
	using ArchiveType::ArchiveType;
	using ArchiveType::Tell;

	const TArray<FFileRegion>& GetFileRegions() const
	{
		return FileRegions;
	}

	virtual void PushFileRegionType(EFileRegionType Type) override final
	{
		check(CurrentRegion.Offset == 0);
		CurrentRegion.Offset = Tell();
		CurrentRegion.Type = Type;
	}

	virtual void PopFileRegionType() override final
	{
		CurrentRegion.Length = Tell() - CurrentRegion.Offset;
		FileRegions.Add(CurrentRegion);
		CurrentRegion = FFileRegion();
	}

private:
	TArray<FFileRegion> FileRegions;
	FFileRegion CurrentRegion;
};

using FFileRegionMemoryWriter = TFileRegionArchive<FLargeMemoryWriter>;
