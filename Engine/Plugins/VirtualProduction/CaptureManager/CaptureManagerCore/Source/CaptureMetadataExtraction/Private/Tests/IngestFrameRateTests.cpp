// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Utils/FFProbeFrameRateResolution.h"
#include "Utils/ParseTakeUtils.h"

// Coverage for the ffprobe frame-rate selection helpers: rational parsing and
// the constant- vs variable-frame-rate resolution policy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCaptureExtractFrameRateTest,
	"MetaHuman.Capture.Ingest.VFRFrameRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FCaptureExtractFrameRateTest::RunTest(const FString& InParameters)
{
	using namespace UE::CaptureManager::Private;

	auto Rate = [](const TCHAR* InString) -> TOptional<FFrameRate>
		{
			return ParseFFProbeRational(InString);
		};

	// Rational parsing: well-formed, strictly-positive only.
	TestTrue(TEXT("parse 30000/1001"), ParseFFProbeRational(TEXT("30000/1001")).IsSet());
	TestFalse(TEXT("reject 0/0"), ParseFFProbeRational(TEXT("0/0")).IsSet());
	TestFalse(TEXT("reject missing denominator"), ParseFFProbeRational(TEXT("90000")).IsSet());
	TestFalse(TEXT("reject negative numerator"), ParseFFProbeRational(TEXT("-30/1")).IsSet());

	// End-to-end frame-rate resolution across the cases the policy cares about. A
	// null argument means the field was absent from the ffprobe output.
	auto Resolve = [&Rate](const TCHAR* InBase, const TCHAR* InAverage)
		{
			return ResolveFFProbeFrameRate(
				InBase ? Rate(InBase) : TOptional<FFrameRate>(),
				InAverage ? Rate(InAverage) : TOptional<FFrameRate>());
		};

	const FResolvedFrameRate Cfr = Resolve(TEXT("30000/1001"), TEXT("30000/1001"));
	TestTrue(TEXT("normal CFR uses base, no warning"), Cfr.Resolution == EFFProbeFrameRateResolution::BaseRateTrusted);
	TestTrue(TEXT("normal CFR rate ~29.97"), FMath::IsNearlyEqual(Cfr.Rate.AsDecimal(), 29.97, 0.01));

	const FResolvedFrameRate Vfr = Resolve(TEXT("90000/1"), TEXT("2632500/87509"));
	TestTrue(TEXT("VFR collapse falls back to average"), Vfr.Resolution == EFFProbeFrameRateResolution::VariableFrameRate);
	TestTrue(TEXT("VFR rate ~30.08"), FMath::IsNearlyEqual(Vfr.Rate.AsDecimal(), 30.08, 0.01));

	const FResolvedFrameRate Avi = Resolve(TEXT("30/1"), TEXT("30/1"));
	TestTrue(TEXT("low-timescale CFR keeps base silently"), Avi.Resolution == EFFProbeFrameRateResolution::BaseRateTrusted);
	TestTrue(TEXT("AVI rate == 30"), FMath::IsNearlyEqual(Avi.Rate.AsDecimal(), 30.0, 0.01));

	// A constant-frame-rate file whose avg_frame_rate is slightly off (dropped
	// frames, short clip) must keep its exact base rate, never be mistaken for VFR.
	const FResolvedFrameRate OffAverage = Resolve(TEXT("30/1"), TEXT("299/10"));
	TestTrue(TEXT("CFR with slightly-off average keeps base, no false VFR"), OffAverage.Resolution == EFFProbeFrameRateResolution::BaseRateTrusted);

	const FResolvedFrameRate HighSpeed = Resolve(TEXT("1200/1"), TEXT("1200/1"));
	TestTrue(TEXT("genuine high-speed CFR kept (base near average)"), HighSpeed.Resolution == EFFProbeFrameRateResolution::BaseRateTrusted);

	const FResolvedFrameRate BaseMissing = Resolve(nullptr, TEXT("30000/1001"));
	TestTrue(TEXT("absent r_frame_rate uses average"), BaseMissing.Resolution == EFFProbeFrameRateResolution::BaseRateMissing);

	const FResolvedFrameRate NoAverage = Resolve(TEXT("90000/1"), nullptr);
	TestTrue(TEXT("base with no average kept (collapse cannot be confirmed)"), NoAverage.Resolution == EFFProbeFrameRateResolution::BaseRateTrusted);

	const FResolvedFrameRate Nothing = Resolve(nullptr, nullptr);
	TestTrue(TEXT("nothing usable yields default"), Nothing.Resolution == EFFProbeFrameRateResolution::NoRate);

	return true;
}

// A container timescale of 90000/1 (the 90 kHz QuickTime/MPEG-TS clock) is not a plausible
// capture rate. When the base rate is above the plausibility ceiling, the resolver substitutes
// the measured average if one is available, regardless of how far the average sits from the
// base. If no usable average is available, the base is kept as-is - a known blind spot that
// only the downstream >5000 fps asset gate catches.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCaptureExtractSilentTimescaleCharacterizationTest,
	"MetaHuman.Capture.Ingest.SilentTimescaleCharacterization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FCaptureExtractSilentTimescaleCharacterizationTest::RunTest(const FString& InParameters)
{
	using namespace UE::CaptureManager::Private;

	auto Resolve = [](const TCHAR* InBase, const TCHAR* InAverage)
		{
			return ResolveFFProbeFrameRate(
				InBase ? ParseFFProbeRational(InBase) : TOptional<FFrameRate>(),
				InAverage ? ParseFFProbeRational(InAverage) : TOptional<FFrameRate>());
		};

	// With no usable average to fall back to, the resolver keeps the implausible 90000 fps
	// base via BaseRateTrusted. This is the known blind spot: only the downstream >5000 fps
	// asset gate catches it.
	auto ExpectCollapsedRateKept = [this, &Resolve](const TCHAR* InBase, const TCHAR* InAverage, const FString& InWhat)
		{
			const FResolvedFrameRate Resolved = Resolve(InBase, InAverage);
			TestTrue(FString::Printf(TEXT("%s: resolves via BaseRateTrusted"), *InWhat),
				Resolved.Resolution == EFFProbeFrameRateResolution::BaseRateTrusted);
			TestTrue(FString::Printf(TEXT("%s: still keeps an implausible 90000 fps"), *InWhat),
				FMath::IsNearlyEqual(Resolved.Rate.AsDecimal(), 90000.0, 0.01));
		};

	// avg_frame_rate absent entirely.
	ExpectCollapsedRateKept(TEXT("90000/1"), nullptr, TEXT("avg absent"));

	// avg_frame_rate present but unusable ("0/0"); ParseFFProbeRational rejects it, so
	// the resolver sees no average.
	ExpectCollapsedRateKept(TEXT("90000/1"), TEXT("0/0"), TEXT("avg unusable (0/0)"));

	// Because the 90000 base is not a plausible capture rate, any usable average replaces it
	// via VariableFrameRate - the base being above the plausibility ceiling is what triggers
	// substitution, not how far the average sits from it. Even an average only ~2x below the
	// base is taken as the rate.
	auto ExpectAverageUsed = [this, &Resolve](const TCHAR* InBase, const TCHAR* InAverage, double InExpectedRate, const FString& InWhat)
		{
			const FResolvedFrameRate Resolved = Resolve(InBase, InAverage);
			TestTrue(FString::Printf(TEXT("%s: resolves via VariableFrameRate"), *InWhat),
				Resolved.Resolution == EFFProbeFrameRateResolution::VariableFrameRate);
			TestTrue(FString::Printf(TEXT("%s: uses the average, not the base"), *InWhat),
				FMath::IsNearlyEqual(Resolved.Rate.AsDecimal(), InExpectedRate, 0.01));
		};

	ExpectAverageUsed(TEXT("90000/1"), TEXT("50000/1"), 50000.0, TEXT("avg 50000 (only 1.8x below): still overridden"));
	ExpectAverageUsed(TEXT("90000/1"), TEXT("45000/1"), 45000.0, TEXT("avg 45000 (only 2.0x below): still overridden"));
	ExpectAverageUsed(TEXT("90000/1"), TEXT("30000/1001"), 29.97, TEXT("avg ~29.97 (far below): overridden to a sane rate"));

	// The average is itself the collapsed clock, so the substitution lands right back on
	// 90000 - handled via VariableFrameRate, but the substitute is no better here (the
	// downstream gate catches the result).
	ExpectAverageUsed(TEXT("90000/1"), TEXT("90000/1"), 90000.0, TEXT("avg also collapsed: overridden, but no better"));

	return true;
}

// Covers the ParseFrameRate conversion: snapping a measured rate onto the nearest
// standard whole or NTSC pull-down rate, and mapping inputs that round to zero
// (non-positive, or a positive rate below 0.5 fps) to the invalid 0/1000 rate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCaptureExtractFrameRateSnappingTest,
	"MetaHuman.Capture.Ingest.FrameRateSnapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FCaptureExtractFrameRateSnappingTest::RunTest(const FString& InParameters)
{
	using namespace UE::CaptureManager;

	auto ExpectRate = [this](double InInput, int32 InNumerator, int32 InDenominator, const TCHAR* InWhat)
		{
			const FFrameRate Result = ParseFrameRate(InInput);
			TestTrue(InWhat, Result.Numerator == InNumerator && Result.Denominator == InDenominator);
		};

	// Whole standard rates snap to N/1 (stored as N*1000/1000).
	ExpectRate(24.0, 24000, 1000, TEXT("24 -> 24/1"));
	ExpectRate(25.0, 25000, 1000, TEXT("25 -> 25/1"));
	ExpectRate(30.0, 30000, 1000, TEXT("30 -> 30/1"));
	ExpectRate(50.0, 50000, 1000, TEXT("50 -> 50/1"));
	ExpectRate(60.0, 60000, 1000, TEXT("60 -> 60/1"));

	// NTSC pull-down rates snap to their N*1000/1001 form - one per member of the
	// pull-down family, so every integer that gets a pull-down candidate is pinned.
	ExpectRate(23.976, 24000, 1001, TEXT("23.976 -> 24000/1001"));
	ExpectRate(29.97, 30000, 1001, TEXT("29.97 -> 30000/1001"));
	ExpectRate(47.952, 48000, 1001, TEXT("47.952 -> 48000/1001"));
	ExpectRate(59.94, 60000, 1001, TEXT("59.94 -> 60000/1001"));
	ExpectRate(119.88, 120000, 1001, TEXT("119.88 -> 120000/1001"));
	ExpectRate(239.76, 240000, 1001, TEXT("239.76 -> 240000/1001"));

	// PAL and other non-NTSC integers have no 1000/1001 pull-down, so a slightly-low
	// measurement must snap to the whole rate rather than a fabricated pull-down.
	ExpectRate(49.96, 50000, 1000, TEXT("49.96 -> 50/1, not 50000/1001 (PAL 50 has no pull-down)"));
	ExpectRate(99.9, 100000, 1000, TEXT("99.9 -> 100/1, not 100000/1001 (PAL 100 has no pull-down)"));
	ExpectRate(57.6, 58000, 1000, TEXT("57.6 -> 58/1, not 58000/1001 (58 is not an NTSC rate)"));

	// A non-positive input yields the invalid 0/1000 rate.
	const FFrameRate Zero = ParseFrameRate(0.0);
	TestTrue(TEXT("0 fps yields invalid 0/1000"), Zero.Numerator == 0 && Zero.Denominator == 1000);
	const FFrameRate Negative = ParseFrameRate(-5.0);
	TestTrue(TEXT("negative yields invalid 0/1000"), Negative.Numerator == 0 && Negative.Denominator == 1000);

	// A positive rate below 0.5 fps rounds to zero, so it yields the same invalid rate; the 0.5
	// boundary rounds up to 1 fps and is kept.
	const FFrameRate SubHalf = ParseFrameRate(0.3);
	TestTrue(TEXT("0.3 fps rounds to zero, yields invalid 0/1000"), SubHalf.Numerator == 0 && SubHalf.Denominator == 1000);
	const FFrameRate HalfBoundary = ParseFrameRate(0.5);
	TestTrue(TEXT("0.5 fps rounds up to 1 fps, kept"), HalfBoundary.Numerator == 1000 && HalfBoundary.Denominator == 1000);

	return true;
}

// Exercises the frame-rate resolver at plausible (sub-ceiling) magnitudes, where
// SilentTimescaleCharacterization covers the implausible 90000 fps case above the ceiling.
// The rules for a plausible declared rate:
//
//   - the resolver keeps a plausible declared rate; it only substitutes the average when the
//     declared rate is above the plausibility ceiling.
//   - a plausible declared rate that disagrees with the average beyond a tolerance is kept
//     but flagged (AmbiguousFrameRate). The declared rate is not overwritten with the average,
//     because a genuine capture running below its declared rate (thermal throttling, a mislabel)
//     cannot be distinguished from a real difference.
//   - the base-to-average ratio does not decide the rate: a large ratio on a plausible base is
//     kept-and-flagged, not substituted (see 100 vs 10 below).
//
// The one avg-absent case pins the blind spot: with no average, the resolver cannot cross-check
// a lone base rate, so it is trusted verbatim. This test also records the ParseFrameRate
// 30-vs-29.97 snap crossover, which the resolver itself does not touch.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCaptureExtractPlausibleRateCharacterizationTest,
	"MetaHuman.Capture.Ingest.PlausibleRateCharacterization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FCaptureExtractPlausibleRateCharacterizationTest::RunTest(const FString& InParameters)
{
	using namespace UE::CaptureManager;
	using namespace UE::CaptureManager::Private;

	auto Resolve = [](const TCHAR* InBase, const TCHAR* InAverage)
		{
			return ResolveFFProbeFrameRate(
				InBase ? ParseFFProbeRational(InBase) : TOptional<FFrameRate>(),
				InAverage ? ParseFFProbeRational(InAverage) : TOptional<FFrameRate>());
		};

	auto ExpectResolved = [this, &Resolve](const TCHAR* InBase, const TCHAR* InAverage,
		EFFProbeFrameRateResolution InExpectedResolution, double InExpectedRate, const FString& InWhat)
		{
			const FResolvedFrameRate Resolved = Resolve(InBase, InAverage);
			TestTrue(FString::Printf(TEXT("%s: resolution"), *InWhat),
				Resolved.Resolution == InExpectedResolution);
			TestTrue(FString::Printf(TEXT("%s: rate"), *InWhat),
				FMath::IsNearlyEqual(Resolved.Rate.AsDecimal(), InExpectedRate, 0.01));
		};

	// Agreement: a plausible base within AgreementFactor of the average is a constant
	// frame rate, kept with no flag. The boundary is exclusive (kept at exactly the
	// factor). This tolerance only gates the flag - it never changes the chosen rate.
	ExpectResolved(TEXT("30/1"), TEXT("28/1"), EFFProbeFrameRateResolution::BaseRateTrusted, 30.0, TEXT("30 vs 28 (1.07x): base kept, no flag"));
	ExpectResolved(TEXT("30/1"), TEXT("20/1"), EFFProbeFrameRateResolution::BaseRateTrusted, 30.0, TEXT("30 vs 20 (exactly 1.5x): base kept, boundary exclusive"));

	// Plausible but disagreeing: the declared rate is a real rate, so it is kept (not replaced
	// by the average) and flagged. A plausible 2x throttle/mislabel is kept and surfaced.
	ExpectResolved(TEXT("30/1"), TEXT("19/1"), EFFProbeFrameRateResolution::AmbiguousFrameRate, 30.0, TEXT("30 vs 19 (~1.58x): just past tolerance -> kept + flagged"));
	ExpectResolved(TEXT("60/1"), TEXT("30/1"), EFFProbeFrameRateResolution::AmbiguousFrameRate, 60.0, TEXT("60 vs 30 (2x throttle/mislabel): base kept + flagged"));
	ExpectResolved(TEXT("50/1"), TEXT("25/1"), EFFProbeFrameRateResolution::AmbiguousFrameRate, 50.0, TEXT("50 vs 25 (2x): base kept + flagged"));
	ExpectResolved(TEXT("60/1"), TEXT("29/1"), EFFProbeFrameRateResolution::AmbiguousFrameRate, 60.0, TEXT("60 vs 29 (~2.07x): base kept + flagged"));

	// Disagreement is symmetric: the average sitting above the base is flagged the same
	// way, and the plausible base is still the chosen rate - never overwritten with the
	// higher average.
	ExpectResolved(TEXT("30/1"), TEXT("60/1"), EFFProbeFrameRateResolution::AmbiguousFrameRate, 30.0, TEXT("30 vs 60 (avg above base): base kept + flagged, not overwritten"));

	// The ratio does not decide the rate: 100 fps is a plausible capture rate, so even a
	// 10x gap keeps it (kept + flagged) rather than substituting the average.
	ExpectResolved(TEXT("100/1"), TEXT("10/1"), EFFProbeFrameRateResolution::AmbiguousFrameRate, 100.0, TEXT("100 vs 10 (10x, but 100 is plausible): base kept + flagged"));

	// The plausibility ceiling - not the ratio - triggers substitution. These two straddle
	// it with the same average and a similarly huge gap, yet resolve oppositely: a base
	// just below the ceiling is kept and flagged; just above, it is a collapsed clock and
	// the average is used.
	ExpectResolved(TEXT("4800/1"), TEXT("30/1"), EFFProbeFrameRateResolution::AmbiguousFrameRate, 4800.0, TEXT("4800 vs 30 (base below ceiling): kept + flagged"));
	ExpectResolved(TEXT("5200/1"), TEXT("30/1"), EFFProbeFrameRateResolution::VariableFrameRate, 30.0, TEXT("5200 vs 30 (base above ceiling): collapsed, average used"));

	// Blind spot: with no average there is nothing to cross-check, so a plausible-but-wrong
	// base is trusted verbatim - no flag.
	ExpectResolved(TEXT("60/1"), nullptr, EFFProbeFrameRateResolution::BaseRateTrusted, 60.0, TEXT("60 vs - (avg absent): base trusted, no cross-check"));

	// ParseFrameRate snap crossover between 30/1 (whole) and 30000/1001 (29.97 NTSC).
	// The boundary is the midpoint ~29.985: at or above it snaps to 30, below it to
	// 29.97. A thermally-throttled ~29.96 average therefore snaps to 29.97, not 30.
	auto ExpectSnap = [this](double InInput, int32 InNumerator, int32 InDenominator, const TCHAR* InWhat)
		{
			const FFrameRate Result = ParseFrameRate(InInput);
			TestTrue(InWhat, Result.Numerator == InNumerator && Result.Denominator == InDenominator);
		};

	ExpectSnap(29.99, 30000, 1000, TEXT("29.99 -> 30/1 (just above the crossover)"));
	ExpectSnap(29.98, 30000, 1001, TEXT("29.98 -> 29.97 (just below the crossover)"));
	ExpectSnap(29.96, 30000, 1001, TEXT("29.96 (throttled) -> 29.97, not 30"));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
