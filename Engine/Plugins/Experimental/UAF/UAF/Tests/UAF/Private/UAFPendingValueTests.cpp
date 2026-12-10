// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Module/UAFPendingValue.h"

#include <atomic>
#include <thread>

namespace UE::UAF::Tests::PendingValue
{

// Both halves carry the same number, so a torn read shows up as a mismatch
struct FPairedValue
{
	int64 First = 0;
	int64 Second = 0;
};

TEST_CASE("UAF::PendingValue::Consume", "[UAF][unit][MustPass]")
{
	TPendingValue<int32> Value;

	SECTION("Nothing to consume before the first write")
	{
		CHECK_FALSE(Value.Consume().IsSet());
	}

	SECTION("The last write before a consume wins")
	{
		Value.Set(1);
		Value.Set(2);
		Value.Set(3);
		const TOptional<int32> Consumed = Value.Consume();
		REQUIRE(Consumed.IsSet());
		CHECK(*Consumed == 3);
	}

	SECTION("A write is consumed only once")
	{
		Value.Set(7);
		CHECK(Value.Consume().IsSet());
		CHECK_FALSE(Value.Consume().IsSet());
	}

	SECTION("A write after a consume is pending again")
	{
		Value.Set(1);
		(void)Value.Consume();
		Value.Set(2);
		const TOptional<int32> Consumed = Value.Consume();
		REQUIRE(Consumed.IsSet());
		CHECK(*Consumed == 2);
	}
}

TEST_CASE("UAF::PendingValue::Repeat", "[UAF][unit][MustPass]")
{
	TPendingValue<int32> Value;

	SECTION("Repeat before any write leaves nothing to consume")
	{
		Value.Repeat();
		CHECK_FALSE(Value.Consume().IsSet());
	}

	SECTION("Repeat makes the last consumed value pending once more")
	{
		Value.Set(5);
		(void)Value.Consume();
		Value.Repeat();
		const TOptional<int32> Consumed = Value.Consume();
		REQUIRE(Consumed.IsSet());
		CHECK(*Consumed == 5);
		CHECK_FALSE(Value.Consume().IsSet());
	}

	SECTION("Repeat keeps an unconsumed write")
	{
		Value.Set(5);
		Value.Set(6);
		Value.Repeat();
		const TOptional<int32> Consumed = Value.Consume();
		REQUIRE(Consumed.IsSet());
		CHECK(*Consumed == 6);
	}
}

TEST_CASE("UAF::PendingValue::ConcurrentWriters", "[UAF][unit][MustPass]")
{
	TPendingValue<FPairedValue> Value;
	std::atomic<bool> bStop = false;
	std::atomic<int32> NumStartedWriters = 0;

	auto Writer = [&Value, &bStop, &NumStartedWriters](int64 InStart)
	{
		Value.Set(FPairedValue{ InStart, InStart });
		++NumStartedWriters;
		for (int64 Number = InStart + 2; !bStop.load(); Number += 2)
		{
			Value.Set(FPairedValue{ Number, Number });
		}
	};
	std::thread EvenWriter(Writer, 0);
	std::thread OddWriter(Writer, 1);

	// Consume only once both writers run, so a slow thread start cannot leave nothing to read
	while (NumStartedWriters.load() < 2)
	{
		std::this_thread::yield();
	}

	int32 TornReads = 0;
	int32 Reads = 0;
	for (int32 Attempt = 0; Attempt < 200000; ++Attempt)
	{
		if (const TOptional<FPairedValue> Consumed = Value.Consume())
		{
			++Reads;
			TornReads += Consumed->First != Consumed->Second ? 1 : 0;
		}
	}

	bStop = true;
	EvenWriter.join();
	OddWriter.join();

	CHECK(Reads > 0);
	CHECK(TornReads == 0);
}

} // namespace UE::UAF::Tests::PendingValue
