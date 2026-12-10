// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureData.h"

#include "CoreTypes.h"
#include "ImgMediaSource.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogFootageFrameRateSpec, Log, All);

BEGIN_DEFINE_SPEC(FootageFrameRateSpec, "MetaHuman.Capture.FootageFrameRate"
	, EAutomationTestFlags_ApplicationContextMask
	| EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<UFootageCaptureData> CaptureData;
	UImgMediaSource* AddSequence(TArray<TObjectPtr<UImgMediaSource>>& InArray, FFrameRate InRate);
END_DEFINE_SPEC(FootageFrameRateSpec)

UImgMediaSource* FootageFrameRateSpec::AddSequence(TArray<TObjectPtr<UImgMediaSource>>& InArray, FFrameRate InRate)
{
	UImgMediaSource* Sequence = NewObject<UImgMediaSource>(CaptureData.Get());
	Sequence->FrameRateOverride = InRate;
	InArray.Add(Sequence);
	return Sequence;
}

void FootageFrameRateSpec::Define()
{
	BeforeEach([this]()
	{
		CaptureData.Reset(NewObject<UFootageCaptureData>());
	});

	AfterEach([this]()
	{
		CaptureData.Reset();
	});

	Describe("IsImageSequenceFrameRateSuspicious", [this]()
	{
		It("does not flag a standard 30 fps override", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(30, 1));
			TestFalse("IsImageSequenceFrameRateSuspicious", CaptureData->IsImageSequenceFrameRateSuspicious(0));
		});

		It("does not flag high-speed 960 fps", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(960, 1));
			TestFalse("IsImageSequenceFrameRateSuspicious", CaptureData->IsImageSequenceFrameRateSuspicious(0));
		});

		It("flags a collapsed 90000 fps override", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(90000, 1));
			TestTrue("IsImageSequenceFrameRateSuspicious", CaptureData->IsImageSequenceFrameRateSuspicious(0));
		});

		It("does not flag an unset (0/0) override", [this]()
		{
			// 0/0 is the ImgMediaSource "do not override" sentinel; the sequence falls back to the
			// media's own rate, so an absent override must never be flagged. (A default-constructed
			// FFrameRate is 60000/1, a real suspicious value, not "unset" - hence the explicit 0/0.)
			AddSequence(CaptureData->ImageSequences, FFrameRate(0, 0));
			TestFalse("IsImageSequenceFrameRateSuspicious", CaptureData->IsImageSequenceFrameRateSuspicious(0));
		});

		It("does not flag an out-of-range view", [this]()
		{
			TestFalse("IsImageSequenceFrameRateSuspicious", CaptureData->IsImageSequenceFrameRateSuspicious(3));
		});

		It("does not flag exactly at the threshold", [this]()
		{
			// The gate is strictly greater-than, so the threshold rate itself is plausible.
			AddSequence(CaptureData->ImageSequences, FFrameRate(5000, 1));
			TestFalse("IsImageSequenceFrameRateSuspicious", CaptureData->IsImageSequenceFrameRateSuspicious(0));
		});

		It("flags just past the threshold", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(5001, 1));
			TestTrue("IsImageSequenceFrameRateSuspicious", CaptureData->IsImageSequenceFrameRateSuspicious(0));
		});
	});

	Describe("IsDepthSequenceFrameRateSuspicious", [this]()
	{
		It("flags a collapsed 90000 fps depth override", [this]()
		{
			AddSequence(CaptureData->DepthSequences, FFrameRate(90000, 1));
			TestTrue("IsDepthSequenceFrameRateSuspicious", CaptureData->IsDepthSequenceFrameRateSuspicious(0));
		});

		It("does not flag an out-of-range view", [this]()
		{
			TestFalse("IsDepthSequenceFrameRateSuspicious", CaptureData->IsDepthSequenceFrameRateSuspicious(3));
		});
	});

	Describe("GetSuspiciousFrameRateSequences", [this]()
	{
		It("reports nothing when all rates are plausible", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(30, 1));
			AddSequence(CaptureData->DepthSequences, FFrameRate(30, 1));

			const TArray<UFootageCaptureData::FSuspiciousFrameRateSequence> Sequences = CaptureData->GetSuspiciousFrameRateSequences();

			TestFalse("HasSuspiciousFrameRate", CaptureData->HasSuspiciousFrameRate());
			TestEqual("Suspicious sequence count", Sequences.Num(), 0);
		});

		It("reports a suspicious depth sequence while the color sequence is fine", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(60, 1));
			AddSequence(CaptureData->DepthSequences, FFrameRate(90000, 1));

			const TArray<UFootageCaptureData::FSuspiciousFrameRateSequence> Sequences = CaptureData->GetSuspiciousFrameRateSequences();

			TestTrue("HasSuspiciousFrameRate", CaptureData->HasSuspiciousFrameRate());
			if (TestEqual("Suspicious sequence count", Sequences.Num(), 1))
			{
				TestTrue("Flagged sequence is depth", Sequences[0].bIsDepth);
				TestEqual("Flagged view index", Sequences[0].View, 0);
				TestEqual("Flagged sequence rate", Sequences[0].FrameRate, FFrameRate(90000, 1));
			}
		});

		It("reports a suspicious non-primary color sequence", [this]()
		{
			// Pins the image (non-depth) reporting path at a non-zero view: the first color
			// sequence is fine, only the second is suspicious.
			AddSequence(CaptureData->ImageSequences, FFrameRate(60, 1));
			AddSequence(CaptureData->ImageSequences, FFrameRate(90000, 1));

			const TArray<UFootageCaptureData::FSuspiciousFrameRateSequence> Sequences = CaptureData->GetSuspiciousFrameRateSequences();

			if (TestEqual("Suspicious sequence count", Sequences.Num(), 1))
			{
				TestFalse("Flagged sequence is not depth", Sequences[0].bIsDepth);
				TestEqual("Flagged view index", Sequences[0].View, 1);
				TestEqual("Flagged sequence rate", Sequences[0].FrameRate, FFrameRate(90000, 1));
			}
		});
	});

	Describe("SetImageSequenceFrameRate", [this]()
	{
		It("overrides the color sequence rate and updates the asset metadata", [this]()
		{
			UImgMediaSource* Sequence = AddSequence(CaptureData->ImageSequences, FFrameRate(90000, 1));

			const bool bApplied = CaptureData->SetImageSequenceFrameRate(0, FFrameRate(30, 1));

			TestTrue("Setter returned true", bApplied);
			TestEqual("FrameRateOverride", Sequence->FrameRateOverride, FFrameRate(30, 1));
			TestEqual("Metadata.FrameRate", CaptureData->Metadata.FrameRate, 30.0);
			TestFalse("No longer suspicious", CaptureData->HasSuspiciousFrameRate());
		});

		It("rejects an invalid view index", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(30, 1));
			TestFalse("Setter returned false", CaptureData->SetImageSequenceFrameRate(5, FFrameRate(60, 1)));
		});

		It("rejects a non-positive rate", [this]()
		{
			UImgMediaSource* Sequence = AddSequence(CaptureData->ImageSequences, FFrameRate(30, 1));
			TestFalse("Setter returned false", CaptureData->SetImageSequenceFrameRate(0, FFrameRate(0, 1)));
			TestEqual("FrameRateOverride unchanged", Sequence->FrameRateOverride, FFrameRate(30, 1));
		});

		It("overrides a non-primary color sequence without touching the asset metadata", [this]()
		{
			// Only view 0 mirrors into the asset-wide Metadata rate; a higher view updates
			// its own override alone.
			AddSequence(CaptureData->ImageSequences, FFrameRate(30, 1));
			UImgMediaSource* Secondary = AddSequence(CaptureData->ImageSequences, FFrameRate(90000, 1));
			CaptureData->Metadata.FrameRate = 30.0;

			const bool bApplied = CaptureData->SetImageSequenceFrameRate(1, FFrameRate(24, 1));

			TestTrue("Setter returned true", bApplied);
			TestEqual("Secondary FrameRateOverride", Secondary->FrameRateOverride, FFrameRate(24, 1));
			TestEqual("Metadata.FrameRate untouched", CaptureData->Metadata.FrameRate, 30.0);
		});
	});

	Describe("SetDepthSequenceFrameRate", [this]()
	{
		It("overrides the depth sequence rate without touching the asset metadata", [this]()
		{
			UImgMediaSource* Depth = AddSequence(CaptureData->DepthSequences, FFrameRate(90000, 1));
			CaptureData->Metadata.FrameRate = 60.0;

			const bool bApplied = CaptureData->SetDepthSequenceFrameRate(0, FFrameRate(30, 1));

			TestTrue("Setter returned true", bApplied);
			TestEqual("Depth FrameRateOverride", Depth->FrameRateOverride, FFrameRate(30, 1));
			TestEqual("Metadata.FrameRate untouched", CaptureData->Metadata.FrameRate, 60.0);
		});
	});

#if WITH_EDITOR
	Describe("IsDataValid", [this]()
	{
		It("adds a warning for a suspicious asset", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(90000, 1));

			FDataValidationContext Context;
			CaptureData->IsDataValid(Context);

			TestTrue("At least one warning", Context.GetNumWarnings() >= 1);
			TestEqual("No errors", Context.GetNumErrors(), static_cast<uint32>(0));
		});

		It("adds no warning for a plausible asset", [this]()
		{
			AddSequence(CaptureData->ImageSequences, FFrameRate(30, 1));

			FDataValidationContext Context;
			CaptureData->IsDataValid(Context);

			TestEqual("No warnings", Context.GetNumWarnings(), static_cast<uint32>(0));
		});
	});
#endif // WITH_EDITOR
}
