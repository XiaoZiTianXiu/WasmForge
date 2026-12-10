// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaMimalloc.h"

#if defined(UBA_FIND_MEM_LEAK) && UBA_FIND_MEM_LEAK && !defined(MI_STAT)
#define MI_STAT 2
#endif

#if UBA_USE_MIMALLOC
#include "static.c"
#endif

#if defined(UBA_FIND_MEM_LEAK) && UBA_FIND_MEM_LEAK && UBA_USE_MIMALLOC

#if UBA_MIMALLOC_BIN_COUNT != (MI_BIN_HUGE + 1)
#error UBA mimalloc diagnostic bin count must match the bundled mimalloc version
#endif

static uint64_t uba_mimalloc_load_nonnegative(const int64_t* value)
{
	int64_t result = mi_atomic_loadi64_relaxed((_Atomic(int64_t)*)value);
	return result > 0 ? (uint64_t)result : 0;
}

static void uba_mimalloc_copy_count(UbaMimallocStatCount* out, const mi_stat_count_t* value)
{
	out->allocated = uba_mimalloc_load_nonnegative(&value->allocated);
	out->freed = uba_mimalloc_load_nonnegative(&value->freed);
	out->peak = uba_mimalloc_load_nonnegative(&value->peak);
	out->current = uba_mimalloc_load_nonnegative(&value->current);
}

static void uba_mimalloc_copy_counter(UbaMimallocStatCounter* out, const mi_stat_counter_t* value)
{
	out->total = uba_mimalloc_load_nonnegative(&value->total);
	out->count = uba_mimalloc_load_nonnegative(&value->count);
}

void uba_mimalloc_merge_stats(void)
{
	mi_stats_merge();
}

int uba_mimalloc_get_stats(UbaMimallocStats* outStats)
{
	if (outStats == NULL)
		return 0;

	// Fold the calling thread into the atomic process totals. Other long-lived UBA threads
	// merge at their diagnostic collection points and all threads merge when they exit.
	mi_stats_merge();
	memset(outStats, 0, sizeof(*outStats));
	outStats->statLevel = MI_STAT;
	outStats->binCount = UBA_MIMALLOC_BIN_COUNT;
	uba_mimalloc_copy_count(&outStats->segments, &_mi_stats_main.segments);
	uba_mimalloc_copy_count(&outStats->pages, &_mi_stats_main.pages);
	uba_mimalloc_copy_count(&outStats->reserved, &_mi_stats_main.reserved);
	uba_mimalloc_copy_count(&outStats->committed, &_mi_stats_main.committed);
	uba_mimalloc_copy_count(&outStats->reset, &_mi_stats_main.reset);
	uba_mimalloc_copy_count(&outStats->purged, &_mi_stats_main.purged);
	uba_mimalloc_copy_count(&outStats->pageCommitted, &_mi_stats_main.page_committed);
	uba_mimalloc_copy_count(&outStats->abandonedSegments, &_mi_stats_main.segments_abandoned);
	uba_mimalloc_copy_count(&outStats->abandonedPages, &_mi_stats_main.pages_abandoned);
	uba_mimalloc_copy_count(&outStats->threads, &_mi_stats_main.threads);
	uba_mimalloc_copy_count(&outStats->normal, &_mi_stats_main.normal);
	uba_mimalloc_copy_count(&outStats->large, &_mi_stats_main.large);
	uba_mimalloc_copy_count(&outStats->huge, &_mi_stats_main.huge);
	uba_mimalloc_copy_count(&outStats->mallocBytes, &_mi_stats_main.malloc);
	uba_mimalloc_copy_count(&outStats->segmentCache, &_mi_stats_main.segments_cache);
	uba_mimalloc_copy_counter(&outStats->pagesExtended, &_mi_stats_main.pages_extended);
	uba_mimalloc_copy_counter(&outStats->mmapCalls, &_mi_stats_main.mmap_calls);
	uba_mimalloc_copy_counter(&outStats->commitCalls, &_mi_stats_main.commit_calls);
	uba_mimalloc_copy_counter(&outStats->resetCalls, &_mi_stats_main.reset_calls);
	uba_mimalloc_copy_counter(&outStats->purgeCalls, &_mi_stats_main.purge_calls);
	uba_mimalloc_copy_counter(&outStats->pageNoRetire, &_mi_stats_main.page_no_retire);
	uba_mimalloc_copy_counter(&outStats->searches, &_mi_stats_main.searches);

	for (uint32_t binIndex = 0; binIndex != UBA_MIMALLOC_BIN_COUNT; ++binIndex)
	{
		uba_mimalloc_copy_count(outStats->bins + binIndex, _mi_stats_main.normal_bins + binIndex);
		outStats->binSizeBytes[binIndex] = _mi_bin_size((uint8_t)binIndex);
	}

	size_t elapsedMs = 0;
	size_t userMs = 0;
	size_t systemMs = 0;
	size_t rssBytes = 0;
	size_t peakRssBytes = 0;
	size_t commitBytes = 0;
	size_t peakCommitBytes = 0;
	size_t pageFaults = 0;
	mi_process_info(&elapsedMs, &userMs, &systemMs, &rssBytes, &peakRssBytes, &commitBytes, &peakCommitBytes, &pageFaults);
	outStats->processRssBytes = rssBytes;
	outStats->peakProcessRssBytes = peakRssBytes;
	outStats->processCommitBytes = commitBytes;
	outStats->peakProcessCommitBytes = peakCommitBytes;
	outStats->pageFaults = pageFaults;
	return 1;
}

#else

void uba_mimalloc_merge_stats(void)
{
}

int uba_mimalloc_get_stats(UbaMimallocStats* outStats)
{
	(void)outStats;
	return 0;
}

#endif
