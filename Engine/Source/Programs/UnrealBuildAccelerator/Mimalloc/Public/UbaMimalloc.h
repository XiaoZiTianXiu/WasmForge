// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <stdint.h>

// Temporary UBA_FIND_MEM_LEAK bridge for the bundled mimalloc 2 statistics.
// Counts are process totals after participating threads call uba_mimalloc_merge_stats.
#define UBA_MIMALLOC_BIN_COUNT 74

#ifdef __cplusplus
extern "C" {
#endif

typedef struct UbaMimallocStatCount
{
	uint64_t allocated;
	uint64_t freed;
	uint64_t peak;
	uint64_t current;
} UbaMimallocStatCount;

typedef struct UbaMimallocStatCounter
{
	uint64_t total;
	uint64_t count;
} UbaMimallocStatCounter;

typedef struct UbaMimallocStats
{
	uint32_t statLevel;
	uint32_t binCount;
	UbaMimallocStatCount segments;
	UbaMimallocStatCount pages;
	UbaMimallocStatCount reserved;
	UbaMimallocStatCount committed;
	UbaMimallocStatCount reset;
	UbaMimallocStatCount purged;
	UbaMimallocStatCount pageCommitted;
	UbaMimallocStatCount abandonedSegments;
	UbaMimallocStatCount abandonedPages;
	UbaMimallocStatCount threads;
	UbaMimallocStatCount normal;
	UbaMimallocStatCount large;
	UbaMimallocStatCount huge;
	UbaMimallocStatCount mallocBytes;
	UbaMimallocStatCount segmentCache;
	UbaMimallocStatCounter pagesExtended;
	UbaMimallocStatCounter mmapCalls;
	UbaMimallocStatCounter commitCalls;
	UbaMimallocStatCounter resetCalls;
	UbaMimallocStatCounter purgeCalls;
	UbaMimallocStatCounter pageNoRetire;
	UbaMimallocStatCounter searches;
	UbaMimallocStatCount bins[UBA_MIMALLOC_BIN_COUNT];
	uint64_t binSizeBytes[UBA_MIMALLOC_BIN_COUNT];
	uint64_t processRssBytes;
	uint64_t peakProcessRssBytes;
	uint64_t processCommitBytes;
	uint64_t peakProcessCommitBytes;
	uint64_t pageFaults;
} UbaMimallocStats;

void uba_mimalloc_merge_stats(void);
int uba_mimalloc_get_stats(UbaMimallocStats* outStats);

#ifdef __cplusplus
}
#endif
