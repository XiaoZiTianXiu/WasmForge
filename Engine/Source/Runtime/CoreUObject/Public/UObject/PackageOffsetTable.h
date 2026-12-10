// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/CoreDefines.h"

class FArchive;

#define UE_API COREUOBJECT_API

////////////////////////////////////////////////////////////////////////////////
class FPackageOffsetTable
{
public:
	struct FFourCc;
	struct FSpan;

					FPackageOffsetTable();
					~FPackageOffsetTable();
	UE_API FSpan	Find(FFourCc FourCc) const;
	bool			Read(FArchive& Archive);

protected:
	struct FEntry;
	struct FHeader;
	struct FRow;

	TArray<FRow>	Rows;
};

////////////////////////////////////////////////////////////////////////////////
struct FPackageOffsetTable::FFourCc
{
	enum { CcNum = 4 };
	UE_API			FFourCc(const char (&FourCc)[CcNum + 1]);
	char			Value[CcNum];
};

////////////////////////////////////////////////////////////////////////////////
struct FPackageOffsetTable::FSpan
{
	explicit		operator bool () const { return Offset >= 0; }
	int64			Offset = -1;
	int64			Size = 0;
};

#undef UE_API
