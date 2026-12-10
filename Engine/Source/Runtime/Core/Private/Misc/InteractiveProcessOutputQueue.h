// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Misc/Optional.h"

namespace UE::Private
{
	// Thread-safe output queue. Reports exit only after the caller consumes all queued bytes.
	class FInteractiveProcessOutputQueue
	{
	public:
		// A positive threshold lets the reader collect output and reach the exit report.
		explicit FInteractiveProcessOutputQueue(int32 InMaxQueuedBytes)
			: MaxQueuedBytes(InMaxQueuedBytes < 1 ? 1 : InMaxQueuedBytes)
		{
		}

		void Append(TConstArrayView<uint8> Bytes);
		void RecordExit(int32 ReturnCode);

		bool HasRoom();

		// See FInteractiveProcess::ReadOutput().
		TOptional<int32> Read(int32 MaxBytes, TArray<uint8>& OutBytes);

	private:
		const int32 MaxQueuedBytes;
		UE::FMutex Mutex;
		TArray<uint8> QueuedBytes;
		// Consumed prefix. Deferring compaction avoids copying the backlog on every read.
		int32 NumReadBytes = 0;
		TOptional<int32> ExitCode;
	};
}
