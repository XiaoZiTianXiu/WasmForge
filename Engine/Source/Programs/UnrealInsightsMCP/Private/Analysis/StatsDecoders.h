// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "HAL/UnrealMemory.h"
#include "Trace/Analyzer.h"
#include "TraceServices/Utils.h"

/**
 * Single definition of the Stats-batch byte decode shared by both frontends.
 *
 * The split of responsibility is deliberate: this header owns ONLY the pure byte layout and
 * arithmetic -- the 7-bit varint / zig-zag decoders, the thread-id field bias, and the per-sample
 * cycle-diff walk that yields one decoded op at a time. Per-op DISPOSITION stays frontend-side and
 * is supplied as the walk's callback: int64-vs-double promotion, time filtering, counter-name
 * filtering, unknown-name formatting, and summary-only counting all differ between the two
 * frontends and are NOT centralized here.
 *
 * These primitives are private to TraceServices, so they are inlined here.
 */

namespace TraceAnalysisCore
{
	// Stats batch op type. Lower 3 bits of the encoded (StatId|Op) field in a Stats.EventBatch
	// payload. Names mirror those in StatsTraceAnalysis.cpp.
	enum class EOpType : uint8
	{
		Increment  = 0,
		Decrement  = 1,
		AddInteger = 2,
		SetInteger = 3,
		AddFloat   = 4,
		SetFloat   = 5,
	};

	// Read a 7-bit-per-byte little-endian varint at BufferPtr and advance past it. Returns false when
	// the varint runs off BufferEnd -- untrusted payloads must not read past the attachment.
	inline bool Decode7bit(const uint8*& BufferPtr, const uint8* BufferEnd, uint64& OutValue)
	{
		uint64 Value = 0;
		uint64 ByteIndex = 0;
		bool bHasMoreBytes;
		do
		{
			if (BufferPtr >= BufferEnd)
			{
				return false;
			}
			uint8 ByteValue = *BufferPtr++;
			bHasMoreBytes = ByteValue & 0x80;
			Value |= uint64(ByteValue & 0x7f) << (ByteIndex * 7);
			++ByteIndex;
		} while (bHasMoreBytes);
		OutValue = Value;
		return true;
	}

	// Read a zig-zag-encoded signed varint at BufferPtr and advance past it. Bounds semantics match
	// Decode7bit.
	inline bool DecodeZigZag(const uint8*& BufferPtr, const uint8* BufferEnd, int64& OutValue)
	{
		uint64 Z = 0;
		if (!Decode7bit(BufferPtr, BufferEnd, Z))
		{
			return false;
		}
		OutValue = (Z & 1) ? (Z >> 1) ^ -1 : (Z >> 1);
		return true;
	}

	// Resolve the originating thread id for a batch event. A non-zero explicit field is biased into
	// the trace-analysis thread-id space; a zero field falls back to the context's own thread id.
	inline uint32 GetThreadIdField(
		const UE::Trace::IAnalyzer::FOnEventContext& Context,
		const ANSICHAR* FieldName = "ThreadId")
	{
		static const uint32 Bias = 0x70000000;
		uint32 ThreadId = Context.EventData.GetValue<uint32>(FieldName, 0);
		ThreadId |= ThreadId ? Bias : Context.ThreadInfo.GetId();
		return ThreadId;
	}

	// One decoded operation from a Stats.EventBatch / Stats.EventBatch2 payload. The value is carried
	// in its native form -- IntValue for the integer ops (Increment=+1, Decrement=-1, Add/SetInteger =
	// zig-zag), DoubleValue for the float ops (Add/SetFloat, bIsFloat==true). Whether an integer op is
	// later promoted to double is a frontend policy, not the decoder's.
	struct FDecodedStatOp
	{
		uint32 StatId = 0;
		EOpType Op = EOpType::Increment;
		double Time = 0.0;
		bool bIsFloat = false;
		int64 IntValue = 0;
		double DoubleValue = 0.0;
	};

	// Walk one Stats.EventBatch payload, decoding each op in payload order and invoking OnOp once per
	// op with the decoded FDecodedStatOp. bV2 selects the EventBatch2 cycle-reset semantics.
	// InOutLastCycle carries the per-thread cycle accumulator across batches and is updated in place.
	// Returns the count of trailing bytes (BufferEnd - BufferPtr) after the walk: 0 for a well-formed
	// payload, positive when a truncated op aborted the walk early. The caller decides whether a
	// non-zero remainder is worth a diagnostic (the two frontends differ: the export CLI warns, MCP
	// does not). A truncated op never reaches OnOp.
	template <typename FOnOp>
	int64 WalkStatsEventBatch(
		const UE::Trace::IAnalyzer::FOnEventContext& Context,
		bool bV2,
		uint64& InOutLastCycle,
		FOnOp&& OnOp)
	{
		const uint64 BaseTimestamp = Context.EventTime.AsCycle64() - Context.EventTime.GetTimestamp();

		TArrayView<const uint8> DataView =
			TraceServices::FTraceAnalyzerUtils::LegacyAttachmentArray("Data", Context);
		const uint8* BufferPtr = DataView.GetData();
		const uint8* BufferEnd = BufferPtr + DataView.Num();

		while (BufferPtr < BufferEnd)
		{
			uint64 DecodedIdAndOp = 0;
			if (!Decode7bit(BufferPtr, BufferEnd, DecodedIdAndOp))
			{
				break;
			}

			uint64 CycleDiff = 0;
			if (!Decode7bit(BufferPtr, BufferEnd, CycleDiff))
			{
				break;
			}

			// EventBatch2 resets the accumulator when the diff is actually an absolute cycle value.
			if (bV2 && CycleDiff >= BaseTimestamp)
			{
				InOutLastCycle = 0;
			}

			uint64 Cycle = InOutLastCycle + CycleDiff;
			InOutLastCycle = Cycle;

			FDecodedStatOp DecodedOp;
			DecodedOp.StatId = static_cast<uint32>(DecodedIdAndOp >> 3);
			DecodedOp.Op = static_cast<EOpType>(DecodedIdAndOp & 0x7);
			DecodedOp.Time = Context.EventTime.AsSeconds(Cycle);

			bool bDecodedValue = true;
			switch (DecodedOp.Op)
			{
			case EOpType::Increment:
				DecodedOp.IntValue = 1;
				break;
			case EOpType::Decrement:
				DecodedOp.IntValue = -1;
				break;
			case EOpType::AddInteger:
			case EOpType::SetInteger:
				bDecodedValue = DecodeZigZag(BufferPtr, BufferEnd, DecodedOp.IntValue);
				break;
			case EOpType::AddFloat:
			case EOpType::SetFloat:
				DecodedOp.bIsFloat = true;
				bDecodedValue = (BufferEnd - BufferPtr) >= static_cast<int64>(sizeof(double));
				if (bDecodedValue)
				{
					FMemory::Memcpy(&DecodedOp.DoubleValue, BufferPtr, sizeof(double));
					BufferPtr += sizeof(double);
				}
				break;
			default:
				// The op field is 3 bits but StatsTrace only defines 0-5. An unmapped op (6/7)
				// carries no payload to consume, so it reaches OnOp with a zero value and the
				// rest of the batch may be misaligned. Untrusted input: do not assert.
				break;
			}

			if (!bDecodedValue)
			{
				break;
			}

			OnOp(DecodedOp);
		}

		return static_cast<int64>(BufferEnd - BufferPtr);
	}

} // namespace TraceAnalysisCore
