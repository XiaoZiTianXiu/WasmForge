// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/AtomicName.h"

#if WITH_TESTS

#include "HAL/PlatformProcess.h"
#include "HAL/Thread.h"
#include "Tests/TestHarnessAdapter.h"

#include <type_traits>

static_assert(!std::is_copy_constructible_v<FAtomicName>);
static_assert(!std::is_copy_assignable_v<FAtomicName>);

TEST_CASE_NAMED(FAtomicNameRoundTripTest, "System::Core::Misc::AtomicName::RoundTrip", "[ApplicationContextMask][EngineFilter]")
{
	// Also checks that default construction is suitable for the global preview-platform cache.
	static constinit FAtomicName DefaultName;
	CHECK(DefaultName.Load().IsNone());

	const FName Names[] = {
		FName(),
		FName(TEXT("AtomicNameRoundTrip")),
		FName(TEXT("aTOMICnAMErOUNDtRIP")),
		FName(TEXT("AtomicNameRoundTrip_0")),
		FName(TEXT("aTOMICnAMErOUNDtRIP_12345")),
		FName(TEXT("AtomicNameRoundTrip_2147483646")),
		FName(TEXT("AtomicNameRoundTrip_001")),
		FName(TEXT("None_0")),
	};

	FAtomicName Published;
	for (FName Name : Names)
	{
		FAtomicName Initialized(Name);
		const FName InitialValue = Initialized.Load();
		CHECK(InitialValue == Name);
		CHECK(InitialValue.IsEqual(Name, ENameCase::CaseSensitive));
		Published.Store(Name);
		const FName Loaded = Published.Load();
		CHECK(Loaded == Name);
		CHECK(Loaded.IsEqual(Name, ENameCase::CaseSensitive));
		CHECK(Loaded.GetNumber() == Name.GetNumber());
		CHECK(Loaded.ToString() == Name.ToString());
	}
	Published.Store(NAME_None);
	CHECK(Published.Load().IsNone());
}

TEST_CASE_NAMED(FAtomicNameConcurrentPublicationTest, "System::Core::Misc::AtomicName::ConcurrentPublication", "[ApplicationContextMask][EngineFilter]")
{
	if (!FPlatformProcess::SupportsMultithreading())
	{
		return;
	}

	const FName Names[] = {
		FName(),
		FName(TEXT("AtomicNameConcurrentAlpha_17")),
		FName(TEXT("aTOMICnAMEcONCURRENTaLPHA_29")),
		FName(TEXT("AtomicNameConcurrentBeta_301")),
		FName(TEXT("None_0")),
	};
	constexpr int32 NumIterations = 50000;
	FAtomicName Published;
	std::atomic<int32> Ready{0};
	std::atomic<bool> Start{false};
	std::atomic<bool> InvalidSnapshot{false};

	auto WaitForStart = [&]
	{
		Ready.fetch_add(1, std::memory_order_release);
		while (!Start.load(std::memory_order_acquire))
		{
			FPlatformProcess::SleepNoStats(0.0f);
		}
	};
	auto Write = [&](int32 Offset)
	{
		WaitForStart();
		for (int32 Index = 0; Index < NumIterations; ++Index)
		{
			Published.Store(Names[(Index + Offset) % UE_ARRAY_COUNT(Names)]);
		}
	};
	auto Read = [&]
	{
		for (int32 Index = 0; Index < NumIterations; ++Index)
		{
			const FName Snapshot = Published.Load();
			bool bFound = false;
			for (FName Name : Names)
			{
				// Both identities must match the same published name.
				bFound |= (Snapshot == Name) && Snapshot.IsEqual(Name, ENameCase::CaseSensitive);
			}
			if (!bFound)
			{
				InvalidSnapshot.store(true, std::memory_order_relaxed);
			}
		}
	};

	FThread WriterA(TEXT("AtomicName.WriterA"), [&] { Write(0); });
	FThread WriterB(TEXT("AtomicName.WriterB"), [&] { Write(2); });
	FThread Reader(TEXT("AtomicName.Reader"), [&] { WaitForStart(); Read(); });
	while (Ready.load(std::memory_order_acquire) != 3)
	{
		FPlatformProcess::SleepNoStats(0.0f);
	}
	Start.store(true, std::memory_order_release);
	Read();
	WriterA.Join();
	WriterB.Join();
	Reader.Join();
	CHECK_FALSE(InvalidSnapshot.load(std::memory_order_relaxed));
}

#endif // WITH_TESTS
