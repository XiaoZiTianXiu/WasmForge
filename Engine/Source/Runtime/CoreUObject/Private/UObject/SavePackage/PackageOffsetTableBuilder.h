// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/PackageOffsetTable.h"

#define WITH_OFFSET_TABLE 0

#if !defined(WITH_OFFSET_TABLE)
#	define WITH_OFFSET_TABLE (WITH_EDITOR || IS_PROGRAM)
#endif

#if WITH_OFFSET_TABLE

////////////////////////////////////////////////////////////////////////////////
class FPackageOffsetTableBuilder
	: public FPackageOffsetTable
{
public:
	class FSpanScope
	{
	public:
						~FSpanScope();
						FSpanScope(FSpanScope&& Rhs);
		FSpanScope&&	NoDiscard() &&;

	private:
		friend FPackageOffsetTableBuilder;

						FSpanScope() = default;
						FSpanScope(FSpanScope&) = delete;
		FSpanScope&		operator = (FSpanScope&) = delete;
		FSpanScope&		operator = (FSpanScope&&) = delete;
		FPackageOffsetTableBuilder* Table = nullptr;
		FArchive*		Archive = nullptr;
		uint32			Index = INDEX_NONE;
		bool			bNoDiscard = false;
	};

						FPackageOffsetTableBuilder(uint32 InPrimaryNum=16);
	[[nodiscard]] FSpanScope Open(FFourCc FourCc, FArchive& Archive);
	uint32				WritePrimary(FArchive& Archive);
	void				WriteOverflow(FArchive& Archive);

private:
	friend FSpanScope;

	void				Close(const FSpanScope& OpenSpan, FArchive& Archive);
	void				Discard(const FSpanScope& OpenSpan);
	void				CloseOrDiscard(const FSpanScope& OpenSpan, FArchive& Archive);
	void				WriteRows(FArchive& Archive, TConstArrayView<FRow> RowsView) const;
	int64				OverflowOffset = 0;
	uint32				PrimaryNum;
	bool				bIsOpen = false;
};

#else // WITH_OFFSET_TABLE

////////////////////////////////////////////////////////////////////////////////
class FPackageOffsetTableBuilder
{
public:
	class FSpanScope {};
	using FFourCc = FPackageOffsetTable::FFourCc;
	FSpanScope	Open(FFourCc, FArchive&)				{ return {}; }
	uint32		WritePrimary(FArchive&)					{ return 0; }
	void		WriteOverflow(FArchive&)				{}
};

#endif // WITH_OFFSET_TABLE
