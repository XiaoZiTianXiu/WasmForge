// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "IWaveformTransformation.h"
#include "WaveformTransformationMarkers.h"

BEGIN_DEFINE_SPEC(
	FWaveformTransformationMarkersSpec,
	TEXT("Audio.WaveformEditor.Transformations.Markers"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr float SampleRate = 48000.f;
	// A one second trim at the start puts the trim start at this frame.
	static constexpr int64 TrimStartFrame = 48000;

	UWaveformTransformationMarkers* Transformation = nullptr;

	FSoundWaveCuePoint& Loop()
	{
		return Transformation->Markers->CuesAndLoops[0];
	}

	void ExpectPreviewFrames(int64 StartFrame, int64 EndFrame)
	{
		// Whole frames as ProcessAudio reads them, since the default time tolerance would hide a move of a few frames.
		TestEqual(TEXT("Preview start frame"), FMath::FloorToInt64(Transformation->StartLoopTime * SampleRate), StartFrame);
		TestEqual(TEXT("Preview end frame"), FMath::RoundToInt64(Transformation->EndLoopTime * SampleRate), EndFrame);
	}

END_DEFINE_SPEC(FWaveformTransformationMarkersSpec)

void FWaveformTransformationMarkersSpec::Define()
{
	BeforeEach([this]()
	{
		Transformation = NewObject<UWaveformTransformationMarkers>();

		FWaveTransformUObjectConfiguration Configuration;
		Configuration.NumChannels = 1;
		Configuration.SampleRate = SampleRate;
		Configuration.StartTime = 1.f;
		Configuration.EndTime = 3.f;
		Transformation->UpdateConfiguration(Configuration);

		FSoundWaveCuePoint LoopRegion;
		LoopRegion.CuePointID = 0;
		LoopRegion.FramePosition = TrimStartFrame + 12000;
		LoopRegion.FrameLength = 24000;
		LoopRegion.SetLoopRegion(true);
		Transformation->Markers->CuesAndLoops = { LoopRegion };
		Transformation->Markers->SelectedCue = LoopRegion.CuePointID;
		Transformation->SetLoopPreviewing();
	});

	Describe(TEXT("Previewing a selected loop"), [this]()
	{
		It(TEXT("starts at the loop's bounds"), [this]()
		{
			TestTrue(TEXT("Previewing"), Transformation->IsLoopRegionActive());
			ExpectPreviewFrames(12000, 36000);
		});

		It(TEXT("leaves an unmoved loop alone"), [this]()
		{
			TestFalse(TEXT("Preview changed"), Transformation->AdjustLoopPreviewIfNotAligned());
			ExpectPreviewFrames(12000, 36000);
		});

		It(TEXT("follows an end moved by two frames"), [this]()
		{
			Loop().FrameLength += 2;
			TestTrue(TEXT("Preview changed"), Transformation->AdjustLoopPreviewIfNotAligned());
			ExpectPreviewFrames(12000, 36002);
			TestFalse(TEXT("Preview changed again"), Transformation->AdjustLoopPreviewIfNotAligned());
		});

		It(TEXT("follows a start moved by two frames"), [this]()
		{
			Loop().FramePosition += 2;
			Loop().FrameLength -= 2;
			TestTrue(TEXT("Preview changed"), Transformation->AdjustLoopPreviewIfNotAligned());
			ExpectPreviewFrames(12002, 36000);
		});

		It(TEXT("keeps the preview end after its start for a loop that ends before the trim"), [this]()
		{
			Loop().FramePosition = 1000;
			Loop().FrameLength = 2000;
			Transformation->AdjustLoopPreviewIfNotAligned();
			ExpectPreviewFrames(0, UWaveCueArray::MinLoopSize);
			TestTrue(TEXT("Still previewing"), Transformation->IsLoopRegionActive());
		});

		It(TEXT("realigns a start stored just below its frame"), [this]()
		{
			Transformation->StartLoopTime = (12000.0 - 0.0001) / SampleRate;
			TestTrue(TEXT("Preview changed"), Transformation->AdjustLoopPreviewIfNotAligned());
			ExpectPreviewFrames(12000, 36000);
			TestFalse(TEXT("Preview changed again"), Transformation->AdjustLoopPreviewIfNotAligned());
		});

		// A details panel edit of the selected loop goes through SetLoopPreviewing.
		It(TEXT("follows a details panel edit that moves the loop before the trim"), [this]()
		{
			Loop().FramePosition = 1000;
			Loop().FrameLength = 2000;
			Transformation->SetLoopPreviewing();
			ExpectPreviewFrames(0, UWaveCueArray::MinLoopSize);
		});

		It(TEXT("follows a details panel edit by two frames"), [this]()
		{
			Loop().FrameLength += 2;
			Transformation->SetLoopPreviewing();
			ExpectPreviewFrames(12000, 36002);
		});

		// The editor realigns the preview after an undo restores the loop's bounds.
		It(TEXT("follows a loop restored by undo"), [this]()
		{
			Loop().FrameLength = 30000;
			Transformation->PostEditUndo();
			ExpectPreviewFrames(12000, 42000);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
