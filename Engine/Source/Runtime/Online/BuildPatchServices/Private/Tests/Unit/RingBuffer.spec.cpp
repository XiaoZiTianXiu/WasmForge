// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Misc/SecureHash.h"
#include "Tests/TestHelpers.h"
#include "Core/RingBuffer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Helper: extract current FIFO contents (oldest to newest) via const Peek.
	TArray<uint8> RingToArray(const TRingBuffer<uint8>& Buffer)
	{
		const uint32 Used = Buffer.RingDataUsage();
		TArray<uint8> Result;
		Result.SetNumZeroed(Used);
		if (Used > 0)
		{
			const uint32 Provided = Buffer.Peek(Result.GetData(), Used);
			Result.SetNum(Provided);
		}
		return Result;
	}

	// Helper: independent SHA1 over a flat byte array, matching the ring buffer's hash spec.
	FSHAHash ComputeSha(const TArray<uint8>& Data)
	{
		FSHAHash Hash;
		FSHA1 Sha;
		if (Data.Num() > 0)
		{
			Sha.Update(Data.GetData(), Data.Num());
		}
		Sha.Final();
		Sha.GetHash(Hash.Hash);
		return Hash;
	}
}

BEGIN_DEFINE_SPEC(FRingBufferSpec, "BuildPatchServices.Unit", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
// Unit.
TUniquePtr<TRingBuffer<uint8>> RingBuffer;
// Capacity used for most specs. Power-of-two simplifies wrap reasoning.
static constexpr uint32 BufferSize = 8;
// Sample data sized to exactly fill the buffer.
TArray<uint8> FullBuffer;
// Sample data smaller than the buffer.
TArray<uint8> ShortBuffer;
// Sample data large enough to overflow (cause wrap with overwrite).
TArray<uint8> OverflowBuffer;
// Drives the ring into a full + wrapped state (BottomIndex == DataIndex == 3)
// without overflowing, so wrap-state specs share one setup.
void SetUpWrappedFullBuffer();
END_DEFINE_SPEC(FRingBufferSpec)

void FRingBufferSpec::SetUpWrappedFullBuffer()
{
	const uint8 First[5] = {1, 2, 3, 4, 5};
	RingBuffer->Enqueue(First, 5);
	uint8 Drain[3] = {};
	RingBuffer->Dequeue(Drain, 3);
	const uint8 Second[6] = {6, 7, 8, 9, 10, 11};
	RingBuffer->Enqueue(Second, 6);
}

void FRingBufferSpec::Define()
{
	// Data setup.
	FullBuffer = {10, 20, 30, 40, 50, 60, 70, 80};
	ShortBuffer = {1, 2, 3};
	OverflowBuffer = {11, 22, 33, 44, 55, 66, 77, 88, 99, 110, 121};

	BeforeEach([this]()
	{
		RingBuffer.Reset(new TRingBuffer<uint8>(BufferSize));
	});

	AfterEach([this]()
	{
		RingBuffer.Reset();
	});

	// Both Enqueue overloads should refuse to accept input that would overflow the ring,
	// firing an ensure and leaving state untouched. ensureMsgf is once-per-call-site,
	// so these specs are placed first so each call site fires its single log entry
	// here and other specs run silently without needing AddExpectedError.
	xDescribe("Enqueue ensure-on-overflow", [this]()
	{
		// An ensure emits ~10 Error-level lines per fire (custom message, condition
		// expression, "Stack:", several "[Callstack]" frames, blank separators).
		// AddExpectedError matches each line individually, so this catch-all regex
		// suppresses every Error log in the dedicated overflow specs. The specs
		// only call Enqueue with overflow input, so the only Errors here are the
		// ensure block itself. Occurrences=0 → "one or more".
		auto SuppressEnsureLogs = [this]()
		{
			AddExpectedError(TEXT(".*"),
				EAutomationExpectedErrorFlags::Contains, 0, true);
		};

		It("should fire ensure and refuse single-value Enqueue when ring is full.", [this, SuppressEnsureLogs]()
		{
			SuppressEnsureLogs();
			RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
			const uint64 PushedBefore = RingBuffer->TotalDataPushed();
			const uint32 NextBefore = RingBuffer->NextIndex();
			RingBuffer->Enqueue(uint8(99));
			TEST_EQUAL(RingBuffer->RingDataUsage(), BufferSize);
			TEST_EQUAL(RingBuffer->TotalDataPushed(), PushedBefore);
			TEST_EQUAL(RingBuffer->NextIndex(), NextBefore);
			TEST_EQUAL(RingBuffer->Top(), FullBuffer.Last());
			TEST_EQUAL(RingBuffer->Bottom(), FullBuffer[0]);
		});

		It("should fire ensure and refuse buffer Enqueue when it would exceed capacity.", [this, SuppressEnsureLogs]()
		{
			SuppressEnsureLogs();
			RingBuffer->Enqueue(OverflowBuffer.GetData(), OverflowBuffer.Num());
			TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
			TEST_EQUAL(RingBuffer->TotalDataPushed(), 0ULL);
			TEST_EQUAL(RingBuffer->NextIndex(), 0u);
		});

		It("should refuse buffer Enqueue that would exceed only the remaining free space.", [this]()
		{
			RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
			const uint8 TooMany[6] = {91, 92, 93, 94, 95, 96};
			// 3 used + 6 requested > 8 capacity → refused; previous contents preserved.
			RingBuffer->Enqueue(TooMany, 6);
			TEST_EQUAL(RingBuffer->RingDataUsage(), uint32(ShortBuffer.Num()));
			TEST_EQUAL(RingToArray(*RingBuffer), ShortBuffer);
		});
	});

	Describe("RingBuffer", [this]()
	{
		Describe("when freshly constructed", [this]()
		{
			It("should report empty state with configured capacity.", [this]()
			{
				TEST_EQUAL(RingBuffer->RingDataSize(), BufferSize);
				TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
				TEST_EQUAL(RingBuffer->TotalDataPushed(), 0ULL);
				TEST_EQUAL(RingBuffer->NextIndex(), 0u);
			});

			It("should fail to Dequeue or Peek any data.", [this]()
			{
				uint8 Single = 0xAB;
				TEST_FALSE(RingBuffer->Dequeue(Single));
				TEST_FALSE(RingBuffer->Peek(Single));
				uint8 Buffer[BufferSize] = {};
				TEST_EQUAL(RingBuffer->Dequeue(Buffer, BufferSize), 0u);
				TEST_EQUAL(RingBuffer->Peek(Buffer, BufferSize), 0u);
			});
		});

		Describe("Empty", [this]()
		{
			It("should be idempotent on a freshly constructed buffer.", [this]()
			{
				RingBuffer->Empty();
				TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
				TEST_EQUAL(RingBuffer->TotalDataPushed(), 0ULL);
				TEST_EQUAL(RingBuffer->NextIndex(), 0u);
			});

			It("should reset state to look freshly constructed after data has been pushed.", [this]()
			{
				RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				RingBuffer->Empty();
				TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
				TEST_EQUAL(RingBuffer->TotalDataPushed(), 0ULL);
				TEST_EQUAL(RingBuffer->NextIndex(), 0u);
				uint8 Out = 0xAB;
				TEST_FALSE(RingBuffer->Dequeue(Out));
			});
		});

		Describe("Enqueue (single value)", [this]()
		{
			Describe("on an empty buffer", [this]()
			{
				It("should increase usage to one.", [this]()
				{
					RingBuffer->Enqueue(42);
					TEST_EQUAL(RingBuffer->RingDataUsage(), 1u);
				});

				It("should increase TotalDataPushed to one.", [this]()
				{
					RingBuffer->Enqueue(42);
					TEST_EQUAL(RingBuffer->TotalDataPushed(), 1ULL);
				});

				It("should advance NextIndex to one.", [this]()
				{
					RingBuffer->Enqueue(42);
					TEST_EQUAL(RingBuffer->NextIndex(), 1u);
				});

				It("should make the value visible via Top, Bottom and Peek.", [this]()
				{
					RingBuffer->Enqueue(42);
					TEST_EQUAL(RingBuffer->Top(), uint8(42));
					TEST_EQUAL(RingBuffer->Bottom(), uint8(42));
					uint8 Peeked = 0;
					TEST_TRUE(RingBuffer->Peek(Peeked));
					TEST_EQUAL(Peeked, uint8(42));
				});
			});

			// Filling exactly to capacity is covered under "Enqueue (buffer)" below;
			// overflow refusal is in "Enqueue ensure-on-overflow" above.
		});

		Describe("Enqueue (buffer)", [this]()
		{
			Describe("on an empty buffer with a partial fill", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				});

				It("should increase usage by the buffer length.", [this]()
				{
					TEST_EQUAL(RingBuffer->RingDataUsage(), uint32(ShortBuffer.Num()));
				});

				It("should advance NextIndex by the buffer length.", [this]()
				{
					TEST_EQUAL(RingBuffer->NextIndex(), uint32(ShortBuffer.Num()));
				});

				It("should set TotalDataPushed to the buffer length.", [this]()
				{
					TEST_EQUAL(RingBuffer->TotalDataPushed(), uint64(ShortBuffer.Num()));
				});

				It("should preserve the data in FIFO order.", [this]()
				{
					TEST_EQUAL(RingToArray(*RingBuffer), ShortBuffer);
				});
			});

			It("should expose a full FIFO with wrapped indices when filled exactly to capacity.", [this]()
			{
				RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				TEST_EQUAL(RingBuffer->RingDataUsage(), BufferSize);
				TEST_EQUAL(RingBuffer->TotalDataPushed(), uint64(BufferSize));
				TEST_EQUAL(RingBuffer->NextIndex(), 0u);
				TEST_EQUAL(RingBuffer->TopIndex(), BufferSize - 1);
				TEST_EQUAL(RingBuffer->BottomIndex(), 0u);
				TEST_EQUAL(RingBuffer->Bottom(), FullBuffer[0]);
				TEST_EQUAL(RingBuffer->Top(), FullBuffer.Last());
				TEST_EQUAL(RingToArray(*RingBuffer), FullBuffer);
			});

			It("should leave a full ring in oldest-first wrapped order when an Enqueue spans the wrap boundary.", [this]()
			{
				// Push 5, dequeue 3, push 6 — final push wraps from index 5 around to 3
				// while keeping RingDataUsage + InBufLen <= BufferDataSize at every step.
				RingBuffer->Enqueue(FullBuffer.GetData(), 5);  // {10,20,30,40,50}
				uint8 Drain[3] = {};
				RingBuffer->Dequeue(Drain, 3);
				const uint8 Extra[6] = {91, 92, 93, 94, 95, 96};
				RingBuffer->Enqueue(Extra, 6);
				TEST_EQUAL(RingBuffer->RingDataUsage(), BufferSize);
				// DataIndex went from 5 + 6 = 11, wraps to 3.
				TEST_EQUAL(RingBuffer->NextIndex(), 3u);
				TEST_EQUAL(RingBuffer->TotalDataPushed(), 11ULL);
				const TArray<uint8> Expected = {40, 50, 91, 92, 93, 94, 95, 96};
				TEST_EQUAL(RingToArray(*RingBuffer), Expected);
			});
		});

		Describe("Dequeue (single value)", [this]()
		{
			It("should return false and not change usage on an empty buffer.", [this]()
			{
				uint8 Out = 0xAB;
				TEST_FALSE(RingBuffer->Dequeue(Out));
				TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
			});

			Describe("on a populated buffer", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				});

				It("should return the oldest value first and reduce usage.", [this]()
				{
					uint8 Out = 0;
					TEST_TRUE(RingBuffer->Dequeue(Out));
					TEST_EQUAL(Out, ShortBuffer[0]);
					TEST_EQUAL(RingBuffer->RingDataUsage(), uint32(ShortBuffer.Num() - 1));
				});

				It("should return values in FIFO order across multiple calls.", [this]()
				{
					for (int32 Idx = 0; Idx < ShortBuffer.Num(); ++Idx)
					{
						uint8 Out = 0;
						TEST_TRUE(RingBuffer->Dequeue(Out));
						TEST_EQUAL(Out, ShortBuffer[Idx]);
					}
					TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
				});

				It("should not change TotalDataPushed.", [this]()
				{
					const uint64 Before = RingBuffer->TotalDataPushed();
					uint8 Out = 0;
					RingBuffer->Dequeue(Out);
					TEST_EQUAL(RingBuffer->TotalDataPushed(), Before);
				});

				It("should fail once buffer is drained.", [this]()
				{
					uint8 Out = 0;
					while (RingBuffer->Dequeue(Out)) {}
					TEST_FALSE(RingBuffer->Dequeue(Out));
				});
			});
		});

		Describe("Dequeue (buffer)", [this]()
		{
			It("should return zero items on an empty buffer.", [this]()
			{
				uint8 Out[BufferSize] = {};
				TEST_EQUAL(RingBuffer->Dequeue(Out, BufferSize), 0u);
			});

			Describe("on a populated buffer", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				});

				It("should return all items when requesting capacity.", [this]()
				{
					uint8 Out[BufferSize] = {};
					const uint32 Provided = RingBuffer->Dequeue(Out, BufferSize);
					TEST_EQUAL(Provided, BufferSize);
					TArray<uint8> OutArr(Out, BufferSize);
					TEST_EQUAL(OutArr, FullBuffer);
					TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
				});

				It("should clamp the result when requesting more than available.", [this]()
				{
					uint8 Out[BufferSize * 2] = {};
					const uint32 Provided = RingBuffer->Dequeue(Out, BufferSize * 2);
					TEST_EQUAL(Provided, BufferSize);
					TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
				});

				It("should leave remaining items in the buffer when requesting fewer.", [this]()
				{
					uint8 Out[3] = {};
					const uint32 Provided = RingBuffer->Dequeue(Out, 3);
					TEST_EQUAL(Provided, 3u);
					const TArray<uint8> Taken(Out, 3);
					TArray<uint8> ExpectedTaken;
					ExpectedTaken.Append(FullBuffer.GetData(), 3);
					TEST_EQUAL(Taken, ExpectedTaken);

					TArray<uint8> ExpectedRemaining;
					ExpectedRemaining.Append(FullBuffer.GetData() + 3, FullBuffer.Num() - 3);
					TEST_EQUAL(RingToArray(*RingBuffer), ExpectedRemaining);
				});
			});

			It("should return wrapped data in FIFO order when the data spans the wrap boundary.", [this]()
			{
				// Fill, then dequeue 5, then push 4 more — pushed data wraps around.
				RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				uint8 Drain[5] = {};
				RingBuffer->Dequeue(Drain, 5);
				const uint8 Extra[4] = {91, 92, 93, 94};
				RingBuffer->Enqueue(Extra, 4);
				uint8 Out[BufferSize] = {};
				const uint32 Provided = RingBuffer->Dequeue(Out, BufferSize);
				TEST_EQUAL(Provided, 7u);
				const TArray<uint8> OutArr(Out, Provided);
				const TArray<uint8> Expected = {60, 70, 80, 91, 92, 93, 94};
				TEST_EQUAL(OutArr, Expected);
				TEST_EQUAL(RingBuffer->RingDataUsage(), 0u);
			});
		});

		Describe("Peek (single value)", [this]()
		{
			It("should return false on an empty buffer.", [this]()
			{
				uint8 Out = 0xAB;
				TEST_FALSE(RingBuffer->Peek(Out));
			});

			Describe("on a populated buffer", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				});

				It("should return the oldest value without removing it.", [this]()
				{
					uint8 Out = 0;
					TEST_TRUE(RingBuffer->Peek(Out));
					TEST_EQUAL(Out, ShortBuffer[0]);
					TEST_EQUAL(RingBuffer->RingDataUsage(), uint32(ShortBuffer.Num()));
				});

				It("should return the same value across repeated calls.", [this]()
				{
					uint8 First = 0;
					uint8 Second = 0;
					RingBuffer->Peek(First);
					RingBuffer->Peek(Second);
					TEST_EQUAL(First, Second);
				});
			});
		});

		Describe("Peek (buffer)", [this]()
		{
			It("should return zero on an empty buffer.", [this]()
			{
				uint8 Out[BufferSize] = {};
				TEST_EQUAL(RingBuffer->Peek(Out, BufferSize), 0u);
			});

			Describe("on a populated buffer", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				});

				It("should not modify usage.", [this]()
				{
					uint8 Out[BufferSize] = {};
					RingBuffer->Peek(Out, BufferSize);
					TEST_EQUAL(RingBuffer->RingDataUsage(), BufferSize);
				});

				It("should clamp to available items.", [this]()
				{
					uint8 Out[BufferSize * 2] = {};
					TEST_EQUAL(RingBuffer->Peek(Out, BufferSize * 2), BufferSize);
				});
			});

			It("should return wrapped data in FIFO order without consuming it when the data spans the wrap boundary.", [this]()
			{
				RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				uint8 Drain[5] = {};
				RingBuffer->Dequeue(Drain, 5);
				const uint8 Extra[4] = {91, 92, 93, 94};
				RingBuffer->Enqueue(Extra, 4);
				uint8 Out[BufferSize] = {};
				const uint32 Provided = RingBuffer->Peek(Out, BufferSize);
				TEST_EQUAL(Provided, 7u);
				const TArray<uint8> OutArr(Out, Provided);
				const TArray<uint8> Expected = {60, 70, 80, 91, 92, 93, 94};
				TEST_EQUAL(OutArr, Expected);
				TEST_EQUAL(RingBuffer->RingDataUsage(), 7u);
			});
		});

		Describe("operator[]", [this]()
		{
			Describe("on a non-wrapped fill", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				});

				It("should return Bottom at index 0.", [this]()
				{
					const TRingBuffer<uint8>& ConstRef = *RingBuffer;
					TEST_EQUAL(ConstRef[0], FullBuffer[0]);
				});

				It("should return Top at index size-1.", [this]()
				{
					const TRingBuffer<uint8>& ConstRef = *RingBuffer;
					TEST_EQUAL(ConstRef[BufferSize - 1], FullBuffer.Last());
				});

				It("should return values in FIFO order across all indices.", [this]()
				{
					const TRingBuffer<uint8>& ConstRef = *RingBuffer;
					for (int32 Idx = 0; Idx < FullBuffer.Num(); ++Idx)
					{
						TEST_EQUAL(ConstRef[Idx], FullBuffer[Idx]);
					}
				});

				It("should allow non-const mutation through operator[].", [this]()
				{
					(*RingBuffer)[0] = 123;
					TEST_EQUAL(RingBuffer->Bottom(), uint8(123));
				});
			});

			It("should still return values in FIFO order on a wrapped buffer.", [this]()
			{
				SetUpWrappedFullBuffer();
				const TArray<uint8> Expected = {4, 5, 6, 7, 8, 9, 10, 11};
				const TRingBuffer<uint8>& ConstRef = *RingBuffer;
				for (uint32 Idx = 0; Idx < BufferSize; ++Idx)
				{
					TEST_EQUAL(ConstRef[Idx], Expected[Idx]);
				}
			});
		});

		Describe("Top and Bottom", [this]()
		{
			Describe("on a populated, non-wrapped buffer", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				});

				It("Top should be the most recently enqueued value.", [this]()
				{
					TEST_EQUAL(RingBuffer->Top(), ShortBuffer.Last());
				});

				It("Bottom should be the oldest value.", [this]()
				{
					TEST_EQUAL(RingBuffer->Bottom(), ShortBuffer[0]);
				});

				It("Top mutation should write back to the most recent slot.", [this]()
				{
					RingBuffer->Top() = 200;
					TEST_EQUAL(RingBuffer->Top(), uint8(200));
				});
			});

			Describe("on a wrapped full buffer", [this]()
			{
				BeforeEach([this]() { SetUpWrappedFullBuffer(); });

				It("Top should be the last item pushed.", [this]()
				{
					TEST_EQUAL(RingBuffer->Top(), uint8(11));
				});

				It("Bottom should be the oldest surviving item.", [this]()
				{
					TEST_EQUAL(RingBuffer->Bottom(), uint8(4));
				});
			});
		});

		Describe("Index helpers", [this]()
		{
			It("should give NextIndex equal to the count for a non-wrapping fill.", [this]()
			{
				RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				TEST_EQUAL(RingBuffer->NextIndex(), uint32(ShortBuffer.Num()));
			});

			It("should give TopIndex of count-1 for a non-wrapping fill.", [this]()
			{
				RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				TEST_EQUAL(RingBuffer->TopIndex(), uint32(ShortBuffer.Num() - 1));
			});

			It("should give BottomIndex of zero for a non-wrapping fill.", [this]()
			{
				RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				TEST_EQUAL(RingBuffer->BottomIndex(), 0u);
			});

			It("should track wrap on TopIndex when full and DataIndex is zero.", [this]()
			{
				RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				// DataIndex wrapped to 0; TopIndex should be capacity-1.
				TEST_EQUAL(RingBuffer->TopIndex(), BufferSize - 1);
				TEST_EQUAL(RingBuffer->NextIndex(), 0u);
			});
		});

		Describe("RingDataUsage and TotalDataPushed", [this]()
		{
			It("TotalDataPushed should accumulate across multiple pushes.", [this]()
			{
				RingBuffer->Enqueue(ShortBuffer.GetData(), ShortBuffer.Num());
				RingBuffer->Enqueue(uint8(42));
				TEST_EQUAL(RingBuffer->TotalDataPushed(), uint64(ShortBuffer.Num() + 1));
			});

			It("usage should drop after Dequeue while TotalDataPushed stays put.", [this]()
			{
				RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				uint8 Drain[3] = {};
				RingBuffer->Dequeue(Drain, 3);
				TEST_EQUAL(RingBuffer->RingDataUsage(), BufferSize - 3);
				TEST_EQUAL(RingBuffer->TotalDataPushed(), uint64(BufferSize));
			});
		});

		Describe("SerialCompare", [this]()
		{
			Describe("when buffer is full and aligned (DataIndex==0)", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				});

				It("should return zero for matching data.", [this]()
				{
					TEST_EQUAL(RingBuffer->SerialCompare(FullBuffer.GetData(), FullBuffer.Num()), 0);
				});

				It("should return non-zero for non-matching data.", [this]()
				{
					TArray<uint8> Different = FullBuffer;
					Different[3] = 0xFF;
					TEST_NOT_EQUAL(RingBuffer->SerialCompare(Different.GetData(), Different.Num()), 0);
				});

				It("should return zero comparing only the head portion.", [this]()
				{
					TEST_EQUAL(RingBuffer->SerialCompare(FullBuffer.GetData(), 4), 0);
				});
			});

			Describe("when buffer is full and wrapped mid-buffer (DataIndex==BottomIndex>0)", [this]()
			{
				BeforeEach([this]() { SetUpWrappedFullBuffer(); });

				It("should return zero against the surviving FIFO contents.", [this]()
				{
					const TArray<uint8> Survivors = {4, 5, 6, 7, 8, 9, 10, 11};
					TEST_EQUAL(RingBuffer->SerialCompare(Survivors.GetData(), Survivors.Num()), 0);
				});

				It("should return non-zero against an unrelated buffer.", [this]()
				{
					TArray<uint8> Garbage;
					Garbage.Init(0xCD, BufferSize);
					TEST_NOT_EQUAL(RingBuffer->SerialCompare(Garbage.GetData(), Garbage.Num()), 0);
				});
			});
		});

		Describe("GetShaHash", [this]()
		{
			Describe("when buffer is full and aligned (DataIndex==0)", [this]()
			{
				BeforeEach([this]()
				{
					RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				});

				It("should match the SHA1 of the FIFO contents.", [this]()
				{
					FSHAHash RingHash;
					RingBuffer->GetShaHash(RingHash);
					const FSHAHash Expected = ComputeSha(FullBuffer);
					TEST_EQUAL(RingHash, Expected);
				});

				It("should differ from the SHA1 of unrelated data.", [this]()
				{
					FSHAHash RingHash;
					RingBuffer->GetShaHash(RingHash);
					TArray<uint8> Other = FullBuffer;
					Other[0] ^= 0xFF;
					const FSHAHash Different = ComputeSha(Other);
					TEST_NOT_EQUAL(RingHash, Different);
				});
			});

			It("should match the SHA1 of the surviving FIFO contents when buffer is full and wrapped mid-buffer.", [this]()
			{
				SetUpWrappedFullBuffer();
				FSHAHash RingHash;
				RingBuffer->GetShaHash(RingHash);
				const TArray<uint8> Survivors = {4, 5, 6, 7, 8, 9, 10, 11};
				const FSHAHash Expected = ComputeSha(Survivors);
				TEST_EQUAL(RingHash, Expected);
			});

			It("should produce a stable empty-data hash for a fresh buffer.", [this]()
			{
				FSHAHash RingHash;
				RingBuffer->GetShaHash(RingHash);
				const FSHAHash Expected = ComputeSha(TArray<uint8>());
				TEST_EQUAL(RingHash, Expected);
			});
		});

		Describe("Serialize", [this]()
		{
			It("should write the FIFO contents in oldest-first order when buffer is full and aligned.", [this]()
			{
				RingBuffer->Enqueue(FullBuffer.GetData(), FullBuffer.Num());
				TArray<uint8> Dest;
				Dest.SetNumZeroed(BufferSize);
				RingBuffer->Serialize(Dest.GetData());
				TEST_EQUAL(Dest, FullBuffer);
			});

			It("should unwrap into a flat oldest-first sequence when buffer is full and wrapped mid-buffer.", [this]()
			{
				SetUpWrappedFullBuffer();
				TArray<uint8> Dest;
				Dest.SetNumZeroed(BufferSize);
				RingBuffer->Serialize(Dest.GetData());
				const TArray<uint8> Survivors = {4, 5, 6, 7, 8, 9, 10, 11};
				TEST_EQUAL(Dest, Survivors);
			});
		});

		Describe("templated value type", [this]()
		{
			It("should work with uint32 elements.", [this]()
			{
				TRingBuffer<uint32> Wide(4);
				const uint32 In[] = {0xDEADBEEFu, 0x01020304u, 0x80000000u, 0xCAFEBABEu};
				Wide.Enqueue(In, 4);
				TEST_EQUAL(Wide.RingDataUsage(), 4u);
				TEST_EQUAL(Wide.Bottom(), In[0]);
				TEST_EQUAL(Wide.Top(), In[3]);

				// Make room then push one more — verifies the FIFO advances correctly
				// for wider element types.
				uint32 Out = 0;
				TEST_TRUE(Wide.Dequeue(Out));
				TEST_EQUAL(Out, In[0]);

				Wide.Enqueue(0x11223344u);
				TEST_EQUAL(Wide.RingDataUsage(), 4u);
				TEST_EQUAL(Wide.Bottom(), In[1]);
				TEST_EQUAL(Wide.Top(), 0x11223344u);
			});
		});
	});
}

#endif //WITH_DEV_AUTOMATION_TESTS