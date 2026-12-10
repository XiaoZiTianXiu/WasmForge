// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Math/RandomStream.h"
#include "HAL/PlatformTime.h"
#include "Tests/TestHelpers.h"
#include "Core/BloomFilter.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Deterministic uint64 hash sequence so specs are reproducible across platforms.
	TArray<uint64> MakeHashes(int32 Count, int32 Seed)
	{
		FRandomStream Rng(Seed);
		TArray<uint64> Out;
		Out.Reserve(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			const uint64 Hi = (uint64)Rng.GetUnsignedInt();
			const uint64 Lo = (uint64)Rng.GetUnsignedInt();
			Out.Add((Hi << 32) | Lo);
		}
		return Out;
	}
}

BEGIN_DEFINE_SPEC(FBloomFilterSpec, "BuildPatchServices.Unit", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
TUniquePtr<BuildPatchServices::FBloomFilter> Filter;
END_DEFINE_SPEC(FBloomFilterSpec)

void FBloomFilterSpec::Define()
{
	using namespace BuildPatchServices;

	BeforeEach([this]()
	{
		Filter.Reset(new FBloomFilter());
	});

	AfterEach([this]()
	{
		Filter.Reset();
	});

	Describe("BloomFilter", [this]()
	{
		Describe("when default-constructed", [this]()
		{
			// Constructor allocates a single zeroed row so Insert/MaybeContains are safe before Resize.
			It("should report MaybeContains == false for arbitrary hashes on a fresh, never-inserted filter.", [this]()
			{
				const TArray<uint64> Probes = MakeHashes(64, /*Seed*/ 1);
				for (uint64 H : Probes)
				{
					TEST_FALSE(Filter->MaybeContains(H));
				}
			});

			It("should support Insert and MaybeContains without a prior Resize call.", [this]()
			{
				const uint64 H = 0xA1B2C3D4E5F60718ull;
				Filter->Insert(H);
				TEST_TRUE(Filter->MaybeContains(H));
			});
		});

		Describe("Resize", [this]()
		{
			It("should clamp NumEntries=0 to a usable filter (>=1 row, no crash).", [this]()
			{
				Filter->Resize(0);
				const uint64 H = 0xDEADBEEF12345678ull;
				Filter->Insert(H);
				TEST_TRUE(Filter->MaybeContains(H));
			});

			It("should produce a usable filter for typical sizes.", [this]()
			{
				const int64 Sizes[] = { 1, 16, 1024, 100000 };
				for (int64 N : Sizes)
				{
					Filter->Resize(N);
					const uint64 H = (uint64)N * 0x9E37'79B9'7F4A'7C15ull;
					Filter->Insert(H);
					TEST_TRUE(Filter->MaybeContains(H));
				}
			});

			It("should clamp pathologically large NumEntries to MaxRowCount without exploding allocation.", [this]()
			{
				// Resize internally targets ((N + ColumnCount - 1)/ColumnCount) * TargetBitsPerEntry rows
				// then clamps to MaxRowCount=1<<28. INT64_MAX/2 well exceeds that, so the clamp must engage.
				Filter->Resize(TNumericLimits<int64>::Max() / 2);
				const uint64 H = 0x0123456789ABCDEFull;
				Filter->Insert(H);
				TEST_TRUE(Filter->MaybeContains(H));
			});

			It("should erase prior contents — previously inserted hashes must report false after Resize.", [this]()
			{
				Filter->Resize(1024);
				const TArray<uint64> Inserted = MakeHashes(256, /*Seed*/ 2);
				for (uint64 H : Inserted)
				{
					Filter->Insert(H);
				}

				Filter->Resize(1024);

				int32 SurvivorCount = 0;
				for (uint64 H : Inserted)
				{
					if (Filter->MaybeContains(H))
					{
						++SurvivorCount;
					}
				}
				// Resize zeroes all rows; nothing previously inserted should survive.
				TEST_EQUAL(SurvivorCount, 0);
			});
		});

		Describe("Insert and MaybeContains", [this]()
		{
			It("should report no false negatives for a small set.", [this]()
			{
				Filter->Resize(16);
				const TArray<uint64> Inserted = MakeHashes(16, /*Seed*/ 10);
				for (uint64 H : Inserted)
				{
					Filter->Insert(H);
				}
				for (uint64 H : Inserted)
				{
					TEST_TRUE(Filter->MaybeContains(H));
				}
			});

			It("should report no false negatives for a moderate set spanning many rows.", [this]()
			{
				constexpr int32 N = 100000;
				Filter->Resize(N);
				const TArray<uint64> Inserted = MakeHashes(N, /*Seed*/ 11);
				for (uint64 H : Inserted)
				{
					Filter->Insert(H);
				}
				int32 Misses = 0;
				for (uint64 H : Inserted)
				{
					if (!Filter->MaybeContains(H))
					{
						++Misses;
					}
				}
				TEST_EQUAL(Misses, 0);
			});

			It("should keep observed false-positive rate within a generous bound at the configured bits-per-entry.", [this]()
			{
				// Theoretical FP rate at TargetBitsPerEntry=8 with NumHashes=6 is ~2%.
				// We use 5% as a generous bound to avoid flakes from cache-locality quirks of the blocked layout.
				constexpr int32 N = 50000;
				constexpr int32 ProbeCount = 50000;

				Filter->Resize(N);
				const TArray<uint64> Inserted = MakeHashes(N, /*Seed*/ 20);
				for (uint64 H : Inserted)
				{
					Filter->Insert(H);
				}

				// Disjoint probe set — different seed, and we filter out any accidental overlap.
				TArray<uint64> Probes = MakeHashes(ProbeCount, /*Seed*/ 21);
				const TSet<uint64> InsertedSet(Inserted);
				int32 ProbedTotal = 0;
				int32 FalsePositives = 0;
				for (uint64 H : Probes)
				{
					if (InsertedSet.Contains(H))
					{
						continue;
					}
					++ProbedTotal;
					if (Filter->MaybeContains(H))
					{
						++FalsePositives;
					}
				}

				const double FpRate = ProbedTotal > 0 ? double(FalsePositives) / double(ProbedTotal) : 0.0;
				TestTrue(FString::Printf(TEXT("FP rate %.4f below 0.05 (%d/%d)"), FpRate, FalsePositives, ProbedTotal), FpRate < 0.05);
			});
		});

		Describe("determinism", [this]()
		{
			It("should produce identical MaybeContains results across two filters built with the same Resize+Insert sequence.", [this]()
			{
				constexpr int32 N = 4096;
				const TArray<uint64> Inserted = MakeHashes(N, /*Seed*/ 30);
				const TArray<uint64> Probes   = MakeHashes(1024, /*Seed*/ 31);

				FBloomFilter A;
				A.Resize(N);
				for (uint64 H : Inserted) { A.Insert(H); }

				FBloomFilter B;
				B.Resize(N);
				for (uint64 H : Inserted) { B.Insert(H); }

				int32 Disagreements = 0;
				for (uint64 H : Probes)
				{
					if (A.MaybeContains(H) != B.MaybeContains(H))
					{
						++Disagreements;
					}
				}
				TEST_EQUAL(Disagreements, 0);
			});
		});

		// Manual microbenchmark — disabled in CI. To run locally:
		//   1. Change xDescribe → Describe below.
		//   2. Rebuild BPTOnline-Win64-Development.
		//   3. Run with -TestList=BuildPatchServices and look for "[BloomFilterBench]" lines.
		// Compares TSet<uint64>::Contains (old inventory lookup) vs FBloomFilter::MaybeContains
		// (new early-out) vs the realistic Bloom-then-TSet sequence used in production.
		xDescribe("microbenchmark (manual)", [this]()
		{
			It("compares TSet<uint64>::Contains vs FBloomFilter::MaybeContains for the scanner workload.", [this]()
			{
				// L2 ≈ 1 MB, L3 ≈ 32 MB on typical desktop. Sizes chosen to bracket those:
				//   100K  → TSet ~3 MB (fits L3),  Bloom ~100 KB (fits L2)
				//   1M    → TSet ~32 MB (L3 edge), Bloom ~1 MB  (L2 edge)
				//   10M   → TSet ~320 MB (DRAM),   Bloom ~10 MB (L3)
				const int32 InventorySizes[] = { 100000, 1000000, 10000000 };
				const int32 HitRatesPpm[] = { 50000, 10000, 1000 }; // 5%, 1%, 0.1% — bracket likely scanner mixes
				constexpr int32 ProbeCount = 100000;
				constexpr int32 Iterations = 7; // median of 7 runs to dampen noise

				for (int32 N : InventorySizes)
				for (int32 HitPpm : HitRatesPpm)
				{
					FRandomStream Rng(N);
					TArray<uint64> Inventory;
					Inventory.Reserve(N);
					TSet<uint64> InventorySet;
					InventorySet.Reserve(N);
					BuildPatchServices::FBloomFilter Bloom;
					Bloom.Resize(N);
					for (int32 i = 0; i < N; ++i)
					{
						const uint64 Hi = (uint64)Rng.GetUnsignedInt();
						const uint64 Lo = (uint64)Rng.GetUnsignedInt();
						const uint64 H = (Hi << 32) | Lo;
						Inventory.Add(H);
						InventorySet.Add(H);
						Bloom.Insert(H);
					}

					TArray<uint64> Probes;
					Probes.Reserve(ProbeCount);
					for (int32 i = 0; i < ProbeCount; ++i)
					{
						if (int32(Rng.GetUnsignedInt() % 1000000) < HitPpm)
						{
							Probes.Add(Inventory[Rng.GetUnsignedInt() % N]);
						}
						else
						{
							const uint64 Hi = (uint64)Rng.GetUnsignedInt();
							const uint64 Lo = (uint64)Rng.GetUnsignedInt();
							Probes.Add((Hi << 32) | Lo);
						}
					}

					// Volatile sink defeats DCE so the loops aren't optimized away.
					volatile uint32 Sink = 0;

					// Run the op Iterations+1 times: first run is warmup (discarded),
					// the rest are timed; report the median to dampen scheduler noise.
					auto Time = [&Probes, &Sink](auto&& Op) -> double
					{
						// Warm.
						uint32 W = 0;
						for (uint64 P : Probes) { if (Op(P)) ++W; }
						Sink ^= W;

						TArray<double> Samples;
						Samples.Reserve(Iterations);
						for (int32 it = 0; it < Iterations; ++it)
						{
							const double T0 = FPlatformTime::Seconds();
							uint32 Acc = 0;
							for (uint64 P : Probes) { if (Op(P)) ++Acc; }
							Sink ^= Acc;
							Samples.Add((FPlatformTime::Seconds() - T0) * 1e9 / Probes.Num());
						}
						Samples.Sort();
						return Samples[Samples.Num() / 2];
					};

					const double TSetNs  = Time([&](uint64 P) { return InventorySet.Contains(P); });
					const double BloomNs = Time([&](uint64 P) { return Bloom.MaybeContains(P); });
					const double ComboNs = Time([&](uint64 P) { return Bloom.MaybeContains(P) && InventorySet.Contains(P); });
					(void)Sink;

					const double Speedup = ComboNs > 0.0 ? TSetNs / ComboNs : 0.0;

					AddInfo(FString::Printf(
						TEXT("[BloomFilterBench] N=%-8d hit=%5.2f%% | TSet=%6.1f ns | Bloom-only=%5.1f ns | Bloom+TSet=%6.1f ns | speedup=%.2fx"),
						N, double(HitPpm) / 10000.0, TSetNs, BloomNs, ComboNs, Speedup));
				}
			});
		});
	});
}

#endif //WITH_DEV_AUTOMATION_TESTS
