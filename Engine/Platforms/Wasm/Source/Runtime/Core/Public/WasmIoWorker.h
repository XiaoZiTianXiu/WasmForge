// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The page's IO worker: a plain Worker (no wasm instance) running the engine's fetches into the shared memory. A wasm pthread
// would do the same at the cost of a module instance, which WebKit makes large (a copy of the function table per instance).

#pragma once

#include "CoreTypes.h"

namespace UE::WasmIoWorker
{
	/** Starts the IO worker once and waits for it (any thread but the browser main thread); false if it did not start */
	CORE_API bool Start();

	/**
	 * Starts NumRanges HTTP range fetches on the IO worker and returns. Ranges and Dests are WasmPlatformIoDispatcher.cpp's
	 * FRange and FDest arrays; each range's result (1 read, -1 failed: read it from the file) goes to Results, and the last to
	 * settle sets *State to 1 and wakes its waiter. Every range settles: when none of the batch's open ranges has received a byte
	 * for StallMs, or the batch has been open for MaxBatchMs, its open ranges settle as failed at once and their fetches are
	 * aborted; the batch's other ranges keep their result. The arrays, the URL texts, Results, State and the destinations are lent
	 * to the worker until *State is 1, and only then may the caller free or reuse them; the worker touches none of them after that
	 * (an answer for a range that already settled writes nothing). False if the batch was not posted (NumRanges is not positive,
	 * the worker did not start, or the post failed): nothing is then written
	 */
	CORE_API bool FetchRanges(const void* Ranges, int32 NumRanges, const void* Dests, int32* Results, int32* State, double StallMs, double MaxBatchMs);

	/**
	 * For a thread that waits on the IO worker, about once a second: false once the worker's heartbeat has not moved for 10 s while
	 * the page was visible and this thread kept looking (a worker the browser killed, or one stuck in a loop). The first thread to
	 * find that logs an error and shows the page's stop card ('ue-error' kind abort); every file read waits on the worker, so
	 * there is nothing to fall back to. True while it beats, and before the worker started
	 */
	CORE_API bool CheckWorkerAlive();

	/**
	 * Reads [Offset, Offset + Length) of the file at Url into Dest through the worker's chunk cache, blocking; bytes read or -errno.
	 * A read the network keeps failing (the connection is gone, not an HTTP error) does not return: the page shows its
	 * lost-connection card instead (UE-413185), raised from this waiting thread. A fetch that got no response while the page's
	 * own URL still answers a HEAD (another origin's CORS refusal) fails as a file error
	 */
	CORE_API int64 ReadFile(const char* Url, uint32 ChunkSize, uint64 Offset, uint64 Length, uint8* Dest);

	/** The size of the file at Url (its first access fetches its first chunks), blocking; -ENOENT when the host has no such file,
	 * -EIO when it cannot be fetched otherwise (never 0: 0 is an empty file); does not return when the connection is gone, as ReadFile */
	CORE_API int64 FileSize(const char* Url, uint32 ChunkSize);
}
