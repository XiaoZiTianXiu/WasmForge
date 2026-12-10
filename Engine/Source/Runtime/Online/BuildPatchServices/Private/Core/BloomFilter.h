// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

namespace BuildPatchServices
{
	// Blocked bloom filter following "Cache-, Hash- and Space-Efficient Bloom Filters"
	class FBloomFilter
	{
		// We view the Bloom filter as a 2D array with a fixed number of columns and
		// variable number of rows, depending on how many elements we're indexing.
		static constexpr int32 ColumnShift = 9; // 512 bits (64 bytes) worth of "columns" per row
		static constexpr int32 ColumnCount = 1 << ColumnShift; // Size of a column in bits
		static constexpr int32 ColumnMask = ColumnCount - 1;
		static constexpr int32 ColumnWords = ColumnCount / 32;

		static constexpr int32 MaxRowCount = 1 << 28; // To comfortably stay within 32-bit index bounds

		static constexpr int32 TargetBitsPerEntry = 8;
		static constexpr int32 NumHashes = 6; // Theoretically ideal NumHashes is ln(2)*TargetBitsPerEntry

		struct alignas(ColumnWords * sizeof(uint32)) FRow
		{
			uint32 Words[ColumnWords];
		};

		TArray64<FRow> Rows;

		const FRow& Lookup(uint64 Hash, uint32& OutColIndex, uint32& OutColStep) const
		{ 
			// Grab the row
			const FRow& Row = Rows[((Hash >> 32) * uint64(Rows.Num())) >> 32];

			// Mix the hash bits some more so our column bits are not too directly related to the row index
			// number is just a large 64-bit prime
			uint64 Mixed = Hash * 0xcf18'bcdc'b7a5'6463ull;

			// Get the initial column index and step from the mixed top bits
			OutColIndex = (uint32)((Mixed >> (64 - ColumnShift)) & ColumnMask);
			OutColStep = (uint32)((Mixed >> (64 - 2*ColumnShift)) & ColumnMask);

			return Row;
		}

	public:
		FBloomFilter();

		// Set target size. Resets the filter contents to empty as a side effect.
		void Resize(int64 NumEntries);

		// Insert the given hash.
		void Insert(uint64 Hash)
		{
			uint32 ColIndex, ColStep;
			FRow& Row = const_cast<FRow&>(Lookup(Hash, ColIndex, ColStep));

			// Set all the bits associated with this entry
			for (int32 i = 0; i < NumHashes; i++)
			{
				Row.Words[ColIndex >> 5] |= 1u << (ColIndex & 31);
				ColIndex = (ColIndex + ColStep) & ColumnMask;
			}
		}

		// Checks if we contain a value. Can report false positives, but never false negatives.
		bool MaybeContains(uint64 Hash) const
		{
			uint32 ColIndex, ColStep;
			const FRow& Row = Lookup(Hash, ColIndex, ColStep);

			// Avoid taking branches on the individual bit values
			// This generates a bunch of instructions but it's designed so that
			// all these accesses occur in the same cache line and in typical use cases,
			// ~all the cost of this is just in that first cache miss.
			uint32 Maybe = 1;
			for (int32 i = 0; i < NumHashes; i++)
			{
				Maybe &= Row.Words[ColIndex >> 5] >> (ColIndex & 31);
				ColIndex = (ColIndex + ColStep) & ColumnMask;
			}

			return Maybe != 0;
		}
	};

}
