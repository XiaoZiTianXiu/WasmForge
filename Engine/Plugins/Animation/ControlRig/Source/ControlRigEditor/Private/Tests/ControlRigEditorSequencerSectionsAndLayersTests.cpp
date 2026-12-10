// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/MovieSceneFloatChannel.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneSignedObject.h"
#include "Sequencer/AnimLayers/AnimLayers.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

namespace UE::ControlRigEditor::Tests::SectionChannels
{
	/** Returns a control's type, or Bool when the control does not exist. */
	ERigControlType GetControlType(const FControlRigSequenceFixture& InFixture, FName InControl)
	{
		const FRigControlElement* Control = InFixture.ControlRig ? InFixture.ControlRig->FindControl(InControl) : nullptr;
		return Control ? InFixture.ControlRig->GetHierarchy()->GetControlSettingsTopology(Control).ControlType : ERigControlType::Bool;
	}

	/** True for the control types SetLocalLocation and GetLocalTransform handle. */
	bool IsTransformControl(const FControlRigSequenceFixture& InFixture, FName InControl)
	{
		const ERigControlType Type = GetControlType(InFixture, InControl);
		return Type == ERigControlType::EulerTransform || Type == ERigControlType::Transform || Type == ERigControlType::TransformNoScale;
	}

	/** Keys a control's local location, with zero rotation and unit scale, at a display rate frame. */
	void SetLocalLocation(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InFrame, const FVector& InLocation)
	{
		ULevelSequence* Sequence = InFixture.Sequence.Get();
		switch (GetControlType(InFixture, InControl))
		{
		case ERigControlType::EulerTransform:
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, InFixture.ControlRig, InControl, FFrameNumber(InFrame),
				FEulerTransform(InLocation, FRotator::ZeroRotator, FVector::OneVector));
			break;
		case ERigControlType::Transform:
			UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, InFixture.ControlRig, InControl, FFrameNumber(InFrame), FTransform(InLocation));
			break;
		case ERigControlType::TransformNoScale:
			UControlRigSequencerEditorLibrary::SetLocalControlRigTransformNoScale(Sequence, InFixture.ControlRig, InControl, FFrameNumber(InFrame),
				FTransformNoScale(InLocation, FQuat::Identity));
			break;
		default:
			break;
		}
	}

	/** True when any of the control's translation channels has a key at a display rate frame. */
	bool HasKeyAt(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InDisplayFrame)
	{
		const FChannelMapInfo* ChannelInfo = InFixture.Section->ControlChannelMap.Find(InControl);
		TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const FFrameNumber Tick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		for (int32 Offset = 0; ChannelInfo && Offset < 3; ++Offset)
		{
			const int32 ChannelIndex = ChannelInfo->ChannelIndex + Offset;
			if (Channels.IsValidIndex(ChannelIndex) && Channels[ChannelIndex]->GetData().FindKey(Tick) != INDEX_NONE)
			{
				return true;
			}
		}
		return false;
	}

	/** Reads a control's local transform at a display rate frame. */
	FTransform GetLocalTransform(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InFrame)
	{
		ULevelSequence* Sequence = InFixture.Sequence.Get();
		switch (GetControlType(InFixture, InControl))
		{
		case ERigControlType::EulerTransform:
			return UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, InFixture.ControlRig, InControl, FFrameNumber(InFrame)).ToFTransform();
		case ERigControlType::Transform:
			return UControlRigSequencerEditorLibrary::GetLocalControlRigTransform(Sequence, InFixture.ControlRig, InControl, FFrameNumber(InFrame));
		case ERigControlType::TransformNoScale:
			return UControlRigSequencerEditorLibrary::GetLocalControlRigTransformNoScale(Sequence, InFixture.ControlRig, InControl, FFrameNumber(InFrame)).ToFTransform();
		default:
			return FTransform::Identity;
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSectionChannelsTest,
	"AI.ControlRigEditorSequencer.SectionChannels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSectionChannelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::SectionChannels;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadBasicControlsMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("The BasicIKChain mesh and BasicControls_CtrlRig do not load; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the BasicControls Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FName MainSRT(TEXT("MainSRT"));
	const FName Box(TEXT("Box"));
	if (!TestTrue(TEXT("BasicControls_CtrlRig has MainSRT and Box transform controls"), IsTransformControl(Fixture, MainSRT) && IsTransformControl(Fixture, Box)))
	{
		return false;
	}

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, MainSRT, Box]()
	{
		const FControlRigSectionTransformMask Default = UControlRigSequencerEditorLibrary::GetControlRigSectionTransformMask(Fixture.Section);
		TestTrue(TEXT("A new section animates every transform channel"), Default.bTranslationX && Default.bRotationY && Default.bScaleZ);
		TestFalse(TEXT("A new section leaves the Weight channel out"), Default.bWeight);

		FControlRigSectionTransformMask Mask = Default;
		Mask.bTranslationX = false;
		Mask.bScaleZ = false;
		UControlRigSequencerEditorLibrary::SetControlRigSectionTransformMask(Fixture.Section, Mask);
		const FControlRigSectionTransformMask ReadBack = UControlRigSequencerEditorLibrary::GetControlRigSectionTransformMask(Fixture.Section);
		TestFalse(TEXT("Translation X is disabled"), ReadBack.bTranslationX);
		TestFalse(TEXT("Scale Z is disabled"), ReadBack.bScaleZ);
		TestTrue(TEXT("Translation Y stays enabled"), ReadBack.bTranslationY);
		UControlRigSequencerEditorLibrary::SetControlRigSectionTransformMask(Fixture.Section, Default);

		SetLocalLocation(Fixture, Box, 10, FVector(50.0, 0.0, 0.0));
		TestTrue(TEXT("Setting Box at frame 10 keys it"), HasKeyAt(Fixture, Box, 10));
		TestTrue(TEXT("Box is keyed away from zero at frame 10"), GetLocalTransform(Fixture, Box, 10).GetLocation().Equals(FVector(50.0, 0.0, 0.0), 0.01));
		UControlRigSequencerEditorLibrary::KeyControlRigSectionZeroValue(Fixture.Section, FFrameNumber(10));
		const FTransform Zeroed = GetLocalTransform(Fixture, Box, 10);
		TestTrue(TEXT("Key Zero Value keys zero location and rotation and unit scale"),
			Zeroed.GetLocation().IsNearlyZero(0.01) && Zeroed.Rotator().IsNearlyZero(0.01) && Zeroed.GetScale3D().Equals(FVector::OneVector, 0.001));

		// With translation X masked out, Key Zero Value still zeroes the channels that remain.
		FControlRigSectionTransformMask NoTranslationX = Default;
		NoTranslationX.bTranslationX = false;
		UControlRigSequencerEditorLibrary::SetControlRigSectionTransformMask(Fixture.Section, NoTranslationX);
		SetLocalLocation(Fixture, Box, 25, FVector(0.0, 20.0, 0.0));
		TestTrue(TEXT("Setting Box at frame 25 after a mask change keys it"), HasKeyAt(Fixture, Box, 25));
		TestEqual(TEXT("Box is keyed away from zero at frame 25"), GetLocalTransform(Fixture, Box, 25).GetLocation().Y, 20.0, 0.01);
		UControlRigSequencerEditorLibrary::KeyControlRigSectionZeroValue(Fixture.Section, FFrameNumber(25));
		TestEqual(TEXT("Key Zero Value with a masked channel zeroes the unmasked channels"), GetLocalTransform(Fixture, Box, 25).GetLocation().Y, 0.0, 0.01);
		UControlRigSequencerEditorLibrary::SetControlRigSectionTransformMask(Fixture.Section, Default);

		// Selected controls only: MainSRT is zeroed and Box keeps its local value.
		SetLocalLocation(Fixture, MainSRT, 30, FVector(0.0, 0.0, 7.0));
		SetLocalLocation(Fixture, Box, 30, FVector(0.0, 0.0, 12.0));
		TestTrue(TEXT("Setting MainSRT and Box at frame 30 keys them"), HasKeyAt(Fixture, MainSRT, 30) && HasKeyAt(Fixture, Box, 30));
		TestTrue(TEXT("MainSRT is keyed away from zero at frame 30"), GetLocalTransform(Fixture, MainSRT, 30).GetLocation().Equals(FVector(0.0, 0.0, 7.0), 0.01));
		TestTrue(TEXT("Box is keyed away from zero at frame 30"), GetLocalTransform(Fixture, Box, 30).GetLocation().Equals(FVector(0.0, 0.0, 12.0), 0.01));
		UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { MainSRT });
		UControlRigSequencerEditorLibrary::KeyControlRigSectionZeroValue(Fixture.Section, FFrameNumber(30), true);
		TestTrue(TEXT("Key Zero Value on selected controls zeroes MainSRT"), GetLocalTransform(Fixture, MainSRT, 30).GetLocation().IsNearlyZero(0.01));
		TestTrue(TEXT("Key Zero Value on selected controls leaves the local value of Box"),
			GetLocalTransform(Fixture, Box, 30).GetLocation().Equals(FVector(0.0, 0.0, 12.0), 0.01));
		UControlRigSequencerEditorLibrary::ClearSelection();

		UControlRigSequencerEditorLibrary::KeyControlRigSectionWeight(Fixture.Section, FFrameNumber(5), 0.25f);
		TestTrue(TEXT("Keying the weight enables the Weight channel"), UControlRigSequencerEditorLibrary::GetControlRigSectionTransformMask(Fixture.Section).bWeight);
		const UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FFrameTime TickTime = FFrameRate::TransformTime(FFrameTime(5), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
		float WeightAtFrame = 0.0f;
		TestTrue(TEXT("The Weight channel has a value at the keyed frame"), Fixture.Section->Weight.Evaluate(TickTime, WeightAtFrame));
		TestEqual(TEXT("The Weight channel holds the keyed weight"), WeightAtFrame, 0.25f, 0.001f);

		const FFrameNumber WeightTick = FFrameRate::TransformTime(FFrameTime(15), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		UControlRigSequencerEditorLibrary::KeyControlRigSectionWeight(Fixture.Section, WeightTick, 0.75f, EMovieSceneTimeUnit::TickResolution);
		float WeightAtTick = 0.0f;
		TestTrue(TEXT("The Weight channel has a value at the keyed tick"), Fixture.Section->Weight.Evaluate(FFrameTime(WeightTick), WeightAtTick));
		TestEqual(TEXT("A weight keyed at tick resolution lands on that tick"), WeightAtTick, 0.75f, 0.001f);
	});
	TestEqual(TEXT("Section channel success paths raise nothing"), Errors.Num(), 0);

	FBoundSkeletalCube Cube(Fixture, FTransform(FVector(20.0, 0.0, 0.0)));
	UMovieScene3DTransformSection* TransformSection = Cube.IsValid() ? AddTransformSection(Fixture, Cube.Binding.BindingID) : nullptr;
	if (TestNotNull(TEXT("A bound actor has a Transform section"), TransformSection) && TransformSection)
	{
		Errors = CaptureScriptErrors([TransformSection]()
		{
			UControlRigSequencerEditorLibrary::KeyControlRigSectionWeight(TransformSection, FFrameNumber(0), 1.0f);
		});
		TestTrue(TEXT("Keying the weight of a section that is not a Control Rig section raises"), IsSingleError(Errors,
			*FString::Printf(TEXT("KeyControlRigSectionWeight: Section '%s' is not a Control Rig section"), *TransformSection->GetName())));
	}

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigSectionTransformMask(nullptr, FControlRigSectionTransformMask());
	});
	TestTrue(TEXT("A null section raises"), IsSingleError(Errors, TEXT("SetControlRigSectionTransformMask: The section is null")));

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::KeyControlRigSectionWeight(nullptr, FFrameNumber(0), 1.0f);
	});
	TestTrue(TEXT("Keying the weight of a null section raises"), IsSingleError(Errors, TEXT("KeyControlRigSectionWeight: The section is null")));

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::KeyControlRigSectionZeroValue(nullptr, FFrameNumber(0));
	});
	TestTrue(TEXT("Keying zero values on a null section raises"), IsSingleError(Errors, TEXT("KeyControlRigSectionZeroValue: The section is null")));

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::GetControlRigSectionTransformMask(nullptr);
	});
	TestTrue(TEXT("Reading the mask of a null section raises"), IsSingleError(Errors, TEXT("GetControlRigSectionTransformMask: The section is null")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayerKeysTest,
	"AI.ControlRigEditorSequencer.AnimLayerKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayerKeysTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(0),
			FEulerTransform(FVector(10.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(20),
			FEulerTransform(FVector(30.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
		UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
		TestEqual(TEXT("A layer is added for the selected control"), UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection(), 1);
		UControlRigSequencerEditorLibrary::SetAnimLayerKey(1);
		UControlRigSequencerEditorLibrary::SetAnimLayerPassthroughKey(1);
		UControlRigSequencerEditorLibrary::AdjustmentBlendAnimLayer(1);
	});
	TestEqual(TEXT("Anim layer key, passthrough key and adjustment blend raise nothing"), Errors.Num(), 0);

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::SetAnimLayerPassthroughKey(99);
	});
	TestTrue(TEXT("An out-of-range layer raises"), IsSingleError(Errors, TEXT("SetAnimLayerPassthroughKey: Anim layer index 99 is out of range")));

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::AdjustmentBlendAnimLayer(0);
	});
	TestTrue(TEXT("Adjustment blending the Base layer raises"), IsSingleError(Errors, TEXT("The Base layer cannot be adjustment blended")));
	return true;
}

namespace UE::ControlRigEditor::Tests::AnimLayerValues
{
	/** Moves the Sequencer playhead to a display-rate frame of the fixture sequence. */
	void MovePlayheadTo(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			Sequencer->SetGlobalTime(FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()));
		}
	}

	/** Each section of the fixture track with its anim layer index, blend type and location X keys, plus the evaluated location X at the frames. */
	FString DescribeLayers(const FControlRigSequenceFixture& InFixture, const TArray<int32>& InFrames)
	{
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const TArray<UAnimLayer*> AnimLayers = UControlRigSequencerEditorLibrary::GetAnimLayers(false);
		TArray<FString> Sections;
		for (UMovieSceneSection* Section : InFixture.Track->GetAllSections())
		{
			UMovieSceneControlRigParameterSection* ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(Section);
			const int32 LayerIndex = AnimLayers.IndexOfByPredicate([Section](const UAnimLayer* AnimLayer) { return AnimLayer && AnimLayer->HasSection(*Section); });
			const FChannelMapInfo* ChannelInfo = ControlRigSection ? ControlRigSection->ControlChannelMap.Find(InFixture.ControlName) : nullptr;
			TArrayView<FMovieSceneFloatChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			TArray<FString> Keys;
			if (ChannelInfo && Channels.IsValidIndex(ChannelInfo->ChannelIndex))
			{
				const TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channels[ChannelInfo->ChannelIndex]->GetData();
				for (int32 Index = 0; Index < Data.GetTimes().Num(); ++Index)
				{
					const FFrameTime DisplayTime = FFrameRate::TransformTime(FFrameTime(Data.GetTimes()[Index]), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate());
					Keys.Add(FString::Printf(TEXT("%.1f:%.3f"), DisplayTime.AsDecimal(), Data.GetValues()[Index].Value));
				}
			}
			Sections.Add(FString::Printf(TEXT("layer %d %s keys [%s]"), LayerIndex,
				*StaticEnum<EMovieSceneBlendType>()->GetNameStringByValue(static_cast<int64>(Section->GetBlendType().Get())), *FString::Join(Keys, TEXT(", "))));
		}
		TArray<FString> Evaluated;
		for (const int32 Frame : InFrames)
		{
			Evaluated.Add(FString::Printf(TEXT("%d:%.3f"), Frame, UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(InFixture.Sequence.Get(),
				InFixture.ControlRig, InFixture.ControlName, FFrameNumber(Frame)).GetLocation().X));
		}
		return FString::Printf(TEXT("%s | evaluated x [%s]"), *FString::Join(Sections, TEXT(" ; ")), *FString::Join(Evaluated, TEXT(", ")));
	}

	/** The location X key value of the fixture control on an anim layer's section of the fixture track at a display-rate frame, or unset when there is none. */
	TOptional<double> LayerKeyAt(const FControlRigSequenceFixture& InFixture, int32 InLayerIndex, int32 InDisplayFrame)
	{
		const TArray<UAnimLayer*> AnimLayers = UControlRigSequencerEditorLibrary::GetAnimLayers(false);
		if (!AnimLayers.IsValidIndex(InLayerIndex) || !AnimLayers[InLayerIndex])
		{
			return TOptional<double>();
		}
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const FFrameNumber Tick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		for (UMovieSceneSection* Section : InFixture.Track->GetAllSections())
		{
			UMovieSceneControlRigParameterSection* ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(Section);
			const FChannelMapInfo* ChannelInfo = ControlRigSection ? ControlRigSection->ControlChannelMap.Find(InFixture.ControlName) : nullptr;
			TArrayView<FMovieSceneFloatChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			if (AnimLayers[InLayerIndex]->HasSection(*Section) && ChannelInfo && Channels.IsValidIndex(ChannelInfo->ChannelIndex))
			{
				const int32 KeyIndex = Channels[ChannelInfo->ChannelIndex]->GetData().FindKey(Tick);
				return KeyIndex != INDEX_NONE ? TOptional<double>(Channels[ChannelInfo->ChannelIndex]->GetData().GetValues()[KeyIndex].Value) : TOptional<double>();
			}
		}
		return TOptional<double>();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayerValuesTest,
	"AI.ControlRigEditorSequencer.AnimLayerValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayerValuesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimLayerValues;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ControlName;
	const TArray<int32> Frames = { 0, 10, 15, 20 };
	const auto KeyX = [Sequence, ControlRig, Control](int32 InFrame, double InX)
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(InFrame),
			FEulerTransform(FVector(InX, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	};

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &Frames, &KeyX, Sequence, ControlRig, Control]()
	{
		const auto ExpectEvaluated = [this, &Fixture, &Frames, Sequence, ControlRig, Control](const TCHAR* InStep, const TArray<double>& InExpected)
		{
			bool bPassed = true;
			for (int32 Index = 0; Index < Frames.Num() && InExpected.IsValidIndex(Index); ++Index)
			{
				const double Evaluated = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(Frames[Index])).GetLocation().X;
				bPassed &= TestTrue(FString::Printf(TEXT("%s evaluates %.3f at frame %d"), InStep, InExpected[Index], Frames[Index]), FMath::IsNearlyEqual(Evaluated, InExpected[Index], 0.01));
			}
			if (!bPassed)
			{
				AddInfo(FString::Printf(TEXT("%s | %s"), InStep, *DescribeLayers(Fixture, Frames)));
			}
		};
		const auto ExpectLayerKey = [this, &Fixture](const TCHAR* InStep, int32 InLayerIndex, int32 InFrame, double InValue)
		{
			const TOptional<double> Value = LayerKeyAt(Fixture, InLayerIndex, InFrame);
			TestTrue(FString::Printf(TEXT("%s keys %.3f at frame %d on layer %d"), InStep, InValue, InFrame, InLayerIndex), Value.IsSet() && FMath::IsNearlyEqual(Value.GetValue(), InValue, 0.01));
		};

		// Base keys at every checked frame.
		KeyX(0, 0.0);
		KeyX(10, 20.0);
		KeyX(15, 30.0);
		KeyX(20, 40.0);
		ExpectEvaluated(TEXT("The base"), { 0.0, 20.0, 30.0, 40.0 });

		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { Control });
		const int32 LayerIndex = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
		TestEqual(TEXT("The first added layer is index 1, above the Base layer"), LayerIndex, 1);
		TestEqual(TEXT("There are a Base layer and the added layer"), UControlRigSequencerEditorLibrary::GetAnimLayers(false).Num(), 2);
		ExpectEvaluated(TEXT("Adding an empty layer"), { 0.0, 20.0, 30.0, 40.0 });

		// A layer key holds the current offset, zero.
		MovePlayheadTo(Fixture, 10);
		UControlRigSequencerEditorLibrary::SetAnimLayerKey(LayerIndex);
		ExpectLayerKey(TEXT("A layer key"), LayerIndex, 10, 0.0);
		ExpectEvaluated(TEXT("A zero layer key"), { 0.0, 20.0, 30.0, 40.0 });

		// A set lands on the layer as an offset from the base; with one layer key the offset is constant.
		KeyX(10, 50.0);
		ExpectLayerKey(TEXT("Setting x 50 at frame 10"), LayerIndex, 10, 30.0);
		ExpectLayerKey(TEXT("Setting x 50 at frame 10 leaves the base"), 0, 0, 0.0);
		ExpectLayerKey(TEXT("Setting x 50 at frame 10 leaves the base"), 0, 10, 20.0);
		ExpectLayerKey(TEXT("Setting x 50 at frame 10 leaves the base"), 0, 20, 40.0);
		ExpectEvaluated(TEXT("A layer offset of 30"), { 30.0, 50.0, 60.0, 70.0 });

		// A passthrough key zeroes the layer's offset, so frame 15 evaluates to the base.
		MovePlayheadTo(Fixture, 15);
		UControlRigSequencerEditorLibrary::SetAnimLayerPassthroughKey(LayerIndex);
		ExpectLayerKey(TEXT("A passthrough key"), LayerIndex, 15, 0.0);
		ExpectEvaluated(TEXT("A passthrough key at frame 15"), { 30.0, 50.0, 30.0, 40.0 });

	});
	if (!TestEqual(TEXT("Anim layer value steps raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayerAdjustmentBlendTest,
	"AI.ControlRigEditorSequencer.AnimLayerAdjustmentBlend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayerAdjustmentBlendTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimLayerValues;
	FControlRigSequenceFixture Fixture;
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()) || !Sequencer)
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ControlName;
	const TArray<int32> Frames = { 0, 5, 10, 15, 20, 25, 30 };
	const auto KeyX = [Sequence, ControlRig, Control](int32 InFrame, double InX)
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(InFrame),
			FEulerTransform(FVector(InX, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	};
	const auto EvaluatedX = [Sequence, ControlRig, Control](int32 InFrame)
	{
		return UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(InFrame)).GetLocation().X;
	};

	// Linear keys, so the base holds flat between equal keys.
	const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &Frames, &KeyX, &EvaluatedX, ControlRig, Control]()
	{
		// A stepped base: 0, 10, 10, 20, 20, 30, 30 at frames 0 to 30 in steps of 5, holding over 5-10, 15-20 and 25-30.
		const TArray<double> BaseValues = { 0.0, 10.0, 10.0, 20.0, 20.0, 30.0, 30.0 };
		for (int32 Index = 0; Index < Frames.Num(); ++Index)
		{
			KeyX(Frames[Index], BaseValues[Index]);
		}

		// An additive layer from 0 at frame 0 to 50 at frame 30.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { Control });
		const int32 LayerIndex = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
		KeyX(0, 0.0);
		KeyX(30, 80.0);
		TestTrue(TEXT("The layer keys an offset of 50 at frame 30"), FMath::IsNearlyEqual(LayerKeyAt(Fixture, LayerIndex, 30).Get(0.0), 50.0, 0.01));

		// Applied additively, the layer changes every frame, so the base's holds are lost.
		TestFalse(TEXT("Without adjustment blending the hold from frame 5 to 10 is lost"), FMath::IsNearlyEqual(EvaluatedX(5), EvaluatedX(10), 0.01));
		TestTrue(TEXT("Without adjustment blending the layer adds 8.333 by frame 5"), FMath::IsNearlyEqual(EvaluatedX(5), 18.333, 0.01));
		TestTrue(TEXT("Without adjustment blending the layer adds 16.667 by frame 10"), FMath::IsNearlyEqual(EvaluatedX(10), 26.667, 0.01));
		const FString BeforeBlend = DescribeLayers(Fixture, Frames);

		// Adjustment blending keeps the base's holds and still reaches the layer's overall effect.
		UControlRigSequencerEditorLibrary::AdjustmentBlendAnimLayer(LayerIndex);
		TestTrue(TEXT("Adjustment blending keeps the hold from frame 5 to 10"), FMath::IsNearlyEqual(EvaluatedX(5), EvaluatedX(10), 0.01));
		TestTrue(TEXT("Adjustment blending keeps the hold from frame 15 to 20"), FMath::IsNearlyEqual(EvaluatedX(15), EvaluatedX(20), 0.01));
		TestTrue(TEXT("Adjustment blending keeps the hold from frame 25 to 30"), FMath::IsNearlyEqual(EvaluatedX(25), EvaluatedX(30), 0.01));
		TestTrue(TEXT("Adjustment blending reaches the base plus the layer's offset at frame 30"), FMath::IsNearlyEqual(EvaluatedX(30), 80.0, 0.01));
		// The layer offset of 50 spreads evenly over the three moving segments, 16.667 each, and holds where the base holds.
		const TArray<double> Expected = { 0.0, 26.667, 26.667, 53.333, 53.333, 80.0, 80.0 };
		bool bMatches = true;
		for (int32 Index = 1; Index < Frames.Num(); ++Index)
		{
			bMatches &= TestTrue(FString::Printf(TEXT("Adjustment blending evaluates %.3f at frame %d"), Expected[Index], Frames[Index]), FMath::IsNearlyEqual(EvaluatedX(Frames[Index]), Expected[Index], 0.01));
		}
		if (!bMatches)
		{
			AddInfo(FString::Printf(TEXT("[before adjustment blend] %s | [after] %s"), *BeforeBlend, *DescribeLayers(Fixture, Frames)));
		}
	});
	if (!TestEqual(TEXT("Adjustment blending raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

namespace UE::ControlRigEditor::Tests::AnimLayerMerge
{
	/** Frames 0 to 30, every frame. */
	TArray<int32> EveryFrame()
	{
		TArray<int32> Frames;
		for (int32 Frame = 0; Frame <= 30; ++Frame)
		{
			Frames.Add(Frame);
		}
		return Frames;
	}

	/** The fixture control's evaluated location X at each display-rate frame. */
	TArray<double> EvaluateX(const FControlRigSequenceFixture& InFixture, const TArray<int32>& InFrames)
	{
		TArray<double> Values;
		for (const int32 Frame : InFrames)
		{
			Values.Add(UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ControlName,
				FFrameNumber(Frame)).GetLocation().X);
		}
		return Values;
	}

	/** Keys the fixture control's location X at a display-rate frame. */
	void KeyX(const FControlRigSequenceFixture& InFixture, int32 InFrame, double InX)
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ControlName, FFrameNumber(InFrame),
			FEulerTransform(FVector(InX, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	}

	/** Keys the stepped base 0, 10, 10, 20, 20, 30, 30 at frames 0 to 30 in steps of 5, selects the control, and adds a layer of InLayerType; returns the layer index. */
	int32 KeyBaseAndAddLayer(const FControlRigSequenceFixture& InFixture, EAnimLayerType InLayerType)
	{
		const TArray<double> BaseValues = { 0.0, 10.0, 10.0, 20.0, 20.0, 30.0, 30.0 };
		for (int32 Index = 0; Index < BaseValues.Num(); ++Index)
		{
			KeyX(InFixture, Index * 5, BaseValues[Index]);
		}
		UControlRigSequencerEditorLibrary::SelectControlRigControls(InFixture.ControlRig, { InFixture.ControlName });
		const int32 LayerIndex = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
		const TArray<UAnimLayer*> AnimLayers = UControlRigSequencerEditorLibrary::GetAnimLayers(false);
		if (AnimLayers.IsValidIndex(LayerIndex) && InLayerType != EAnimLayerType::Additive)
		{
			AnimLayers[LayerIndex]->SetType(InLayerType);
		}
		return LayerIndex;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayerMergeTest,
	"AI.ControlRigEditorSequencer.AnimLayerMerge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayerMergeTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimLayerValues;
	using namespace UE::ControlRigEditor::Tests::AnimLayerMerge;
	const TArray<int32> KeyedFrames = { 0, 5, 10, 15, 20, 25, 30 };

	// Merges layer 1 into the Base layer and checks that the evaluated values at InCheckFrames are unchanged and layer 1 is gone.
	const auto MergeAndExpectSameResult = [this, &KeyedFrames](const FControlRigSequenceFixture& InFixture, const TCHAR* InLabel, const FMergeAnimLayerSettings& InSettings,
		const TArray<int32>& InCheckFrames)
	{
		const TArray<double> Before = EvaluateX(InFixture, InCheckFrames);
		const FString LayersBefore = DescribeLayers(InFixture, KeyedFrames);
		TestTrue(FString::Printf(TEXT("%s: merging succeeds"), InLabel), UControlRigSequencerEditorLibrary::MergeAnimLayersWithSettings({ 0, 1 }, InSettings));
		TestTrue(FString::Printf(TEXT("%s: the merged layer is gone"), InLabel), UControlRigSequencerEditorLibrary::GetAnimLayers(false).Num() < 2);
		const TArray<double> After = EvaluateX(InFixture, InCheckFrames);
		bool bPassed = true;
		for (int32 Index = 0; Index < InCheckFrames.Num() && Before.IsValidIndex(Index) && After.IsValidIndex(Index); ++Index)
		{
			bPassed &= TestTrue(FString::Printf(TEXT("%s: frame %d evaluates %.3f after merging"), InLabel, InCheckFrames[Index], Before[Index]),
				FMath::IsNearlyEqual(After[Index], Before[Index], 0.01));
		}
		if (!bPassed)
		{
			AddInfo(FString::Printf(TEXT("%s | before %s | after %s"), InLabel, *LayersBefore, *DescribeLayers(InFixture, KeyedFrames)));
		}
	};
	FMergeAnimLayerSettings AllFrames;
	AllFrames.BakingKeySettings = EBakingKeySettings::AllFrames;

	// Additive layer from 0 at frame 0 to 50 at frame 30, merged on every frame and on the keyed frames.
	for (const bool bAllFrames : { true, false })
	{
		FControlRigSequenceFixture Fixture;
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()) || !Sequencer)
		{
			return false;
		}
		const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);
		const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &MergeAndExpectSameResult, &AllFrames, &KeyedFrames, bAllFrames]()
		{
			KeyBaseAndAddLayer(Fixture, EAnimLayerType::Additive);
			KeyX(Fixture, 0, 0.0);
			KeyX(Fixture, 30, 80.0);
			MergeAndExpectSameResult(Fixture, bAllFrames ? TEXT("Additive, all frames") : TEXT("Additive, keyed frames"),
				bAllFrames ? AllFrames : FMergeAnimLayerSettings(), bAllFrames ? EveryFrame() : KeyedFrames);
		});
		if (!TestEqual(TEXT("Merging an additive layer raises nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
	}

	// Override layer keyed 70 at frame 10 and 90 at frame 20: at full weight it replaces the base, at half weight it is halfway to the base.
	{
		FControlRigSequenceFixture Fixture;
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()) || !Sequencer)
		{
			return false;
		}
		const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);
		const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &MergeAndExpectSameResult, &AllFrames, &KeyedFrames]()
		{
			const int32 LayerIndex = KeyBaseAndAddLayer(Fixture, EAnimLayerType::Override);
			const TArray<UAnimLayer*> AnimLayers = UControlRigSequencerEditorLibrary::GetAnimLayers(false);
			if (!TestTrue(TEXT("The override layer exists"), AnimLayers.IsValidIndex(LayerIndex)))
			{
				return;
			}
			TestTrue(TEXT("The layer is an override layer"), AnimLayers[LayerIndex]->GetType() == EAnimLayerType::Override);
			KeyX(Fixture, 10, 70.0);
			KeyX(Fixture, 20, 90.0);
			const TArray<double> FullWeight = EvaluateX(Fixture, { 10, 20 });
			if (!TestTrue(TEXT("At full weight the override layer replaces the base"), FullWeight.Num() == 2
				&& FMath::IsNearlyEqual(FullWeight[0], 70.0, 0.01) && FMath::IsNearlyEqual(FullWeight[1], 90.0, 0.01)))
			{
				AddInfo(FString::Printf(TEXT("Override at full weight | %s"), *DescribeLayers(Fixture, KeyedFrames)));
			}

			AnimLayers[LayerIndex]->SetWeight(0.5);
			const TArray<double> HalfWeight = EvaluateX(Fixture, { 10, 20 });
			if (!TestTrue(TEXT("At half weight the override layer is halfway between the base and the layer"), HalfWeight.Num() == 2
				&& FMath::IsNearlyEqual(HalfWeight[0], 40.0, 0.01) && FMath::IsNearlyEqual(HalfWeight[1], 55.0, 0.01)))
			{
				AddInfo(FString::Printf(TEXT("Override at half weight | %s"), *DescribeLayers(Fixture, KeyedFrames)));
			}
			MergeAndExpectSameResult(Fixture, TEXT("Override at half weight, all frames"), AllFrames, EveryFrame());
		});
		if (!TestEqual(TEXT("Merging an override layer raises nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
	}
	return true;
}

namespace UE::ControlRigEditor::Tests::AnimLayerEffects
{
	/** Keys the fixture control's location X at a display-rate frame. */
	void SetX(const FControlRigSequenceFixture& InFixture, int32 InFrame, double InX)
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ControlName, FFrameNumber(InFrame),
			FEulerTransform(FVector(InX, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	}

	/** The fixture control's evaluated location X at a display-rate frame. */
	double EvalX(const FControlRigSequenceFixture& InFixture, int32 InFrame)
	{
		return UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ControlName,
			FFrameNumber(InFrame)).GetLocation().X;
	}

	/** Keys the base 0:0 and 20:40 (20 at frame 10), selects the control, and adds a layer that keys x 50 at frame 10; returns the layer index. */
	int32 KeyBaseAndLayer(const FControlRigSequenceFixture& InFixture)
	{
		SetX(InFixture, 0, 0.0);
		SetX(InFixture, 20, 40.0);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(InFixture.ControlRig, { InFixture.ControlName });
		const int32 LayerIndex = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
		SetX(InFixture, 10, 50.0);
		return LayerIndex;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayerPropertiesTest,
	"AI.ControlRigEditorSequencer.AnimLayerProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayerPropertiesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimLayerValues;
	using namespace UE::ControlRigEditor::Tests::AnimLayerEffects;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture]()
	{
		const int32 Layer = KeyBaseAndLayer(Fixture);
		TestEqual(TEXT("The layer adds 30 at frame 10"), EvalX(Fixture, 10), 50.0, 0.01);

		const FControlRigAnimLayerProperties Base = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(0);
		TestTrue(TEXT("The Base layer has the Base type"), Base.Type == EControlRigAnimLayerType::Base);
		TestFalse(TEXT("The Base layer is not keyed once a layer is added"), Base.bKeyed);
		const FControlRigAnimLayerProperties Added = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Layer);
		TestFalse(TEXT("The added layer has a name"), Added.Name.IsEmpty());
		TestTrue(TEXT("The added layer is active"), Added.bActive);
		TestFalse(TEXT("The added layer is unlocked"), Added.bLock);
		TestEqual(TEXT("The added layer has full weight"), Added.Weight, 1.0, 0.0001);
		TestTrue(TEXT("The added layer is additive"), Added.Type == EControlRigAnimLayerType::Additive);
		TestTrue(TEXT("The added layer is keyed"), Added.bKeyed);

		// Mute: the layer stops evaluating, and the base shows through.
		FControlRigAnimLayerProperties Properties = Added;
		Properties.bActive = false;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);
		TestFalse(TEXT("Muting reads back"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Layer).bActive);
		TestEqual(TEXT("A muted layer evaluates the base at frame 10"), EvalX(Fixture, 10), 20.0, 0.01);
		Properties.bActive = true;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);
		TestEqual(TEXT("Unmuting restores the layer at frame 10"), EvalX(Fixture, 10), 50.0, 0.01);

		// Weight: half weight adds half the offset.
		Properties.Weight = 0.5;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);
		TestEqual(TEXT("Weight reads back"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Layer).Weight, 0.5, 0.0001);
		TestEqual(TEXT("A half-weight additive layer adds 15 at frame 10"), EvalX(Fixture, 10), 35.0, 0.01);
		Properties.Weight = 1.0;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);

		// Type: an override layer replaces the base instead of adding to it.
		Properties.Type = EControlRigAnimLayerType::Override;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);
		TestTrue(TEXT("Type reads back"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Layer).Type == EControlRigAnimLayerType::Override);
		SetX(Fixture, 10, 50.0);
		TestEqual(TEXT("An override layer keyed 50 evaluates 50 at frame 0, replacing the base"), EvalX(Fixture, 0), 50.0, 0.01);
		// Back to additive: the key keeps its value and is added to the base.
		Properties.Type = EControlRigAnimLayerType::Additive;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);
		TestTrue(TEXT("Switching back to additive keeps the layer key"), FMath::IsNearlyEqual(LayerKeyAt(Fixture, Layer, 10).Get(0.0), 50.0, 0.01));
		TestEqual(TEXT("The additive layer adds its key of 50 at frame 0"), EvalX(Fixture, 0), 50.0, 0.01);
		TestEqual(TEXT("The additive layer adds its key of 50 at frame 10"), EvalX(Fixture, 10), 70.0, 0.01);
		TestEqual(TEXT("The additive layer adds its key of 50 at frame 20"), EvalX(Fixture, 20), 90.0, 0.01);

		// Name.
		Properties.Name = TEXT("Renamed Layer");
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);
		TestEqual(TEXT("Name reads back"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Layer).Name, FString(TEXT("Renamed Layer")));

		// Lock: the layer's sections lock.
		Properties.bLock = true;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);
		TestTrue(TEXT("Lock reads back"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Layer).bLock);
		const TArray<UAnimLayer*> AnimLayers = UControlRigSequencerEditorLibrary::GetAnimLayers(false);
		TArray<UMovieSceneSection*> LayerSections;
		if (AnimLayers.IsValidIndex(Layer))
		{
			AnimLayers[Layer]->GetSections(LayerSections);
		}
		TestTrue(TEXT("Locking locks the layer's sections"), LayerSections.Num() > 0 && LayerSections.FindByPredicate([](const UMovieSceneSection* Section) { return Section && !Section->IsLocked(); }) == nullptr);
		Properties.bLock = false;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Layer, Properties);

		// Keyed: making the Base layer keyed sends new keys to it.
		FControlRigAnimLayerProperties BaseProperties = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(0);
		BaseProperties.bKeyed = true;
		UControlRigSequencerEditorLibrary::SetAnimLayerProperties(0, BaseProperties);
		TestTrue(TEXT("The Base layer reads back as keyed"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(0).bKeyed);
		TestFalse(TEXT("The added layer is no longer keyed"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Layer).bKeyed);
		SetX(Fixture, 5, 99.0);
		TestEqual(TEXT("A set on the keyed Base layer evaluates the set value"), EvalX(Fixture, 5), 99.0, 0.01);
		if (!TestTrue(TEXT("A set on the keyed Base layer keys the base under the layer's 50"), FMath::IsNearlyEqual(LayerKeyAt(Fixture, 0, 5).Get(0.0), 49.0, 0.01)))
		{
			AddInfo(FString::Printf(TEXT("[set on base] %s"), *DescribeLayers(Fixture, { 0, 5, 10, 20 })));
		}
		TestFalse(TEXT("A set does not land on the added layer"), LayerKeyAt(Fixture, Layer, 5).IsSet());
	});
	if (!TestEqual(TEXT("Anim layer property steps raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	// Invalid properties raise and change nothing.
	FControlRigAnimLayerProperties Before = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(1);
	FControlRigAnimLayerProperties Invalid = Before;
	Invalid.Name = TEXT("  ");
	Invalid.Weight = 0.25;
	Errors = CaptureScriptErrors([&Invalid]() { UControlRigSequencerEditorLibrary::SetAnimLayerProperties(1, Invalid); });
	TestTrue(TEXT("An empty name raises"), IsSingleError(Errors, TEXT("The anim layer name cannot be empty")));
	TestEqual(TEXT("A rejected set leaves the weight"), UControlRigSequencerEditorLibrary::GetAnimLayerProperties(1).Weight, Before.Weight, 0.0001);

	Invalid = Before;
	Invalid.Type = EControlRigAnimLayerType::Base;
	Errors = CaptureScriptErrors([&Invalid]() { UControlRigSequencerEditorLibrary::SetAnimLayerProperties(1, Invalid); });
	TestTrue(TEXT("The Base type on another layer raises"), IsSingleError(Errors, TEXT("Only the Base layer can have the Base type")));

	FControlRigAnimLayerProperties BaseInvalid = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(0);
	BaseInvalid.Type = EControlRigAnimLayerType::Override;
	Errors = CaptureScriptErrors([&BaseInvalid]() { UControlRigSequencerEditorLibrary::SetAnimLayerProperties(0, BaseInvalid); });
	TestTrue(TEXT("Another type on the Base layer raises"), IsSingleError(Errors, TEXT("The Base layer's type must be Base")));

	BaseInvalid = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(0);
	BaseInvalid.bKeyed = false;
	Errors = CaptureScriptErrors([&BaseInvalid]() { UControlRigSequencerEditorLibrary::SetAnimLayerProperties(0, BaseInvalid); });
	TestTrue(TEXT("Clearing bKeyed on the keyed layer raises"), IsSingleError(Errors, TEXT("is the keyed layer")));

	Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::GetAnimLayerProperties(9); });
	TestTrue(TEXT("An out-of-range index raises"), IsSingleError(Errors, TEXT("GetAnimLayerProperties: Anim layer index 9 is out of range")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayerMembershipTest,
	"AI.ControlRigEditorSequencer.AnimLayerMembership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayerMembershipTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimLayerValues;
	using namespace UE::ControlRigEditor::Tests::AnimLayerEffects;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture]()
	{
		const int32 Layer = KeyBaseAndLayer(Fixture);

		// Select Objects selects the layer's controls.
		UControlRigSequencerEditorLibrary::ClearSelection();
		UControlRigSequencerEditorLibrary::SelectAnimLayerObjects(Layer);
		TestTrue(TEXT("Selecting the layer's objects selects the control"), Fixture.ControlRig->IsControlSelected(Fixture.ControlName));

		// Select weight channel selects the layer section's weight channel in Sequencer.
		TArray<const IKeyArea*> KeyAreas;
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			// Flushes the deferred track model updates and rebuilds the tree, as the editor tick does.
			{
				UE::MovieScene::FScopedSignedObjectModifyDefer ForceFlush(true);
			}
			Sequencer->RefreshTree();
			UControlRigSequencerEditorLibrary::SelectAnimLayerWeightChannel(Layer);
			Sequencer->GetSelectedKeyAreas(KeyAreas, false);
		}
		TestEqual(TEXT("Selecting the layer's weight channel selects one key area"), KeyAreas.Num(), 1);

		// Remove Selected takes the only control out of the layer, which deletes the emptied layer.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
		TestTrue(TEXT("Removing the selected control from the layer removes it"), UControlRigSequencerEditorLibrary::RemoveSelectedFromAnimLayer(Layer));
		TestEqual(TEXT("Removing the layer's only control deletes the layer"), UControlRigSequencerEditorLibrary::GetAnimLayers(false).Num(), 1);
		TestEqual(TEXT("A control removed from the layer evaluates the base at frame 10"), EvalX(Fixture, 10), 20.0, 0.01);

		// Add Selected puts it into an empty layer.
		UControlRigSequencerEditorLibrary::ClearSelection();
		const int32 EmptyLayer = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
		UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
		TestTrue(TEXT("Adding the selected control to the empty layer adds it"), UControlRigSequencerEditorLibrary::AddSelectedToAnimLayer(EmptyLayer));
		TestFalse(TEXT("Adding it again adds nothing"), UControlRigSequencerEditorLibrary::AddSelectedToAnimLayer(EmptyLayer));
		const TArray<UAnimLayer*> AnimLayers = UControlRigSequencerEditorLibrary::GetAnimLayers(false);
		TestTrue(TEXT("The empty layer now has a section on the track"), AnimLayers.IsValidIndex(EmptyLayer)
			&& Fixture.Track->GetAllSections().ContainsByPredicate([&AnimLayers, EmptyLayer](const UMovieSceneSection* Section) { return Section && AnimLayers[EmptyLayer]->HasSection(*Section); }));
	});
	if (!TestEqual(TEXT("Anim layer membership steps raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
	Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::RemoveSelectedFromAnimLayer(0); });
	TestTrue(TEXT("Removing from the Base layer raises"), IsSingleError(Errors, TEXT("Items cannot be removed from the Base layer")));
	Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::SelectAnimLayerObjects(9); });
	TestTrue(TEXT("Selecting an out-of-range layer raises"), IsSingleError(Errors, TEXT("SelectAnimLayerObjects: Anim layer index 9 is out of range")));

	// A layer with no objects cannot be duplicated.
	UControlRigSequencerEditorLibrary::ClearSelection();
	int32 NothingLayer = INDEX_NONE;
	Errors = CaptureScriptErrors([&NothingLayer]() { NothingLayer = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection(); });
	if (TestEqual(TEXT("Adding a layer with nothing selected raises nothing"), Errors.Num(), 0) && NothingLayer != INDEX_NONE)
	{
		int32 Copy = 0;
		AddExpectedError(TEXT("Anim Layers: Can not duplicate empty layer"), EAutomationExpectedErrorFlags::Contains, 1);
		Errors = CaptureScriptErrors([NothingLayer, &Copy]() { Copy = UControlRigSequencerEditorLibrary::DuplicateAnimLayer(NothingLayer); });
		TestTrue(TEXT("Duplicating an empty layer raises"), IsSingleError(Errors, *FString::Printf(TEXT("Duplicating anim layer %d failed"), NothingLayer)));
		TestEqual(TEXT("Duplicating an empty layer returns no index"), Copy, static_cast<int32>(INDEX_NONE));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayerOperationsTest,
	"AI.ControlRigEditorSequencer.AnimLayerOperations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayerOperationsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimLayerValues;
	using namespace UE::ControlRigEditor::Tests::AnimLayerEffects;
	const TArray<int32> Frames = { 0, 10, 20 };

	// Duplicate doubles an additive offset; Delete removes a layer's effect.
	{
		FControlRigSequenceFixture Fixture;
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
		{
			return false;
		}
		const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);
		const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture]()
		{
			const int32 Layer = KeyBaseAndLayer(Fixture);
			const int32 Copy = UControlRigSequencerEditorLibrary::DuplicateAnimLayer(Layer);
			TestEqual(TEXT("The duplicate is the next layer"), Copy, Layer + 1);
			TestEqual(TEXT("A duplicated additive layer adds its offset twice at frame 10"), EvalX(Fixture, 10), 80.0, 0.01);
			TestTrue(TEXT("Deleting the duplicate succeeds"), UControlRigSequencerEditorLibrary::DeleteAnimLayer(Copy));
			TestEqual(TEXT("Deleting the duplicate removes its offset"), EvalX(Fixture, 10), 50.0, 0.01);
			TestTrue(TEXT("Deleting the last layer succeeds"), UControlRigSequencerEditorLibrary::DeleteAnimLayer(Layer));
			TestEqual(TEXT("Deleting the last layer leaves the base"), EvalX(Fixture, 10), 20.0, 0.01);
		});
		if (!TestEqual(TEXT("Duplicate and delete raise nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
	}

	// Reorder: of two override layers the upper one wins, and reordering swaps them.
	{
		FControlRigSequenceFixture Fixture;
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
		{
			return false;
		}
		const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);
		const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &Frames]()
		{
			const int32 Lower = KeyBaseAndLayer(Fixture);
			FControlRigAnimLayerProperties Properties = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Lower);
			Properties.Type = EControlRigAnimLayerType::Override;
			UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Lower, Properties);
			SetX(Fixture, 10, 50.0);
			const int32 Upper = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
			Properties = UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Upper);
			Properties.Type = EControlRigAnimLayerType::Override;
			UControlRigSequencerEditorLibrary::SetAnimLayerProperties(Upper, Properties);
			SetX(Fixture, 10, 70.0);
			if (!TestEqual(TEXT("The upper override layer wins"), EvalX(Fixture, 10), 70.0, 0.01))
			{
				AddInfo(FString::Printf(TEXT("[two overrides] %s"), *DescribeLayers(Fixture, Frames)));
			}
			TestTrue(TEXT("Reordering succeeds"), UControlRigSequencerEditorLibrary::ReorderAnimLayers(Upper, Lower));
			if (!TestEqual(TEXT("After reordering the other override layer wins"), EvalX(Fixture, 10), 50.0, 0.01))
			{
				AddInfo(FString::Printf(TEXT("[reordered] %s"), *DescribeLayers(Fixture, Frames)));
			}
		});
		if (!TestEqual(TEXT("Reordering raises nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
	}

	// Extract and Collapse keep the evaluated result; values are logged until they are locked in.
	{
		FControlRigSequenceFixture Fixture;
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
		{
			return false;
		}
		const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);
		const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &Frames]()
		{
			const int32 Layer = KeyBaseAndLayer(Fixture);
			UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
			const double BeforeExtract[3] = { EvalX(Fixture, 0), EvalX(Fixture, 10), EvalX(Fixture, 20) };
			const int32 Extracted = UControlRigSequencerEditorLibrary::ExtractAnimLayer(Layer);
			TestEqual(TEXT("Extracting the layer's only control replaces the layer"), UControlRigSequencerEditorLibrary::GetAnimLayers(false).Num(), 2);
			TestEqual(TEXT("The extracted layer takes the layer's index"), Extracted, Layer);
			if (Extracted > 0)
			{
				TestTrue(TEXT("The extracted layer is additive"),
					UControlRigSequencerEditorLibrary::GetAnimLayerProperties(Extracted).Type == EControlRigAnimLayerType::Additive);
				TestTrue(TEXT("The extracted layer keeps the offset of 30 at frame 10"), FMath::IsNearlyEqual(LayerKeyAt(Fixture, Extracted, 10).Get(0.0), 30.0, 0.01));
			}
			for (int32 Index = 0; Index < Frames.Num(); ++Index)
			{
				TestEqual(FString::Printf(TEXT("Extracting keeps the value at frame %d"), Frames[Index]), EvalX(Fixture, Frames[Index]), BeforeExtract[Index], 0.01);
			}

			const double BeforeCollapse[3] = { EvalX(Fixture, 0), EvalX(Fixture, 10), EvalX(Fixture, 20) };
			TestTrue(TEXT("Collapsing succeeds"), UControlRigSequencerEditorLibrary::CollapseControlRigAnimLayers(Fixture.Sequence.Get(), Fixture.Track));
			TestEqual(TEXT("Collapsing leaves one section"), Fixture.Track->GetAllSections().Num(), 1);
			for (int32 Index = 0; Index < Frames.Num(); ++Index)
			{
				TestEqual(FString::Printf(TEXT("Collapsing keeps the value at frame %d"), Frames[Index]), EvalX(Fixture, Frames[Index]), BeforeCollapse[Index], 0.01);
			}
		});
		if (!TestEqual(TEXT("Extracting and collapsing raise nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
	}

	// Create Layers From Selected Tracks: a track with only its base row raises; an additive row becomes an additive layer.
	{
		FControlRigSequenceFixture Fixture;
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()) || !Sequencer)
		{
			return false;
		}
		const FScopedKeyInterpolation LinearKeys(EMovieSceneKeyInterpolation::Linear);
		SetX(Fixture, 0, 0.0);
		SetX(Fixture, 20, 40.0);
		Sequencer->EmptySelection();
		Sequencer->SelectTrack(Fixture.Track);
		AddExpectedError(TEXT("no track rows above the Absolute base section"), EAutomationExpectedErrorFlags::Contains, 1);
		bool bCreated = true;
		TArray<FString> Errors = CaptureScriptErrors([&bCreated]() { bCreated = UControlRigSequencerEditorLibrary::CreateAnimLayersFromSelectedTracks(); });
		TestFalse(TEXT("A track with only its base row creates no layers"), bCreated);
		TestTrue(TEXT("A track with only its base row raises"), IsSingleError(Errors, TEXT("No anim layers were created")));
		TestEqual(TEXT("A track with only its base row leaves no layers"), UControlRigSequencerEditorLibrary::GetAnimLayers(false).Num(), 0);

		UMovieSceneControlRigParameterSection* RowSection = Cast<UMovieSceneControlRigParameterSection>(Fixture.Track->CreateNewSection());
		if (!TestNotNull(TEXT("The track creates an additive row section"), RowSection))
		{
			return false;
		}
		RowSection->SetRange(TRange<FFrameNumber>::All());
		RowSection->SetRowIndex(1);
		Fixture.Track->AddSection(*RowSection);
		const UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FFrameNumber Tick = FFrameRate::TransformTime(FFrameTime(10), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		TArrayView<FMovieSceneFloatChannel*> Channels = RowSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const FChannelMapInfo* ChannelInfo = RowSection->ControlChannelMap.Find(Fixture.ControlName);
		if (!ChannelInfo || !Channels.IsValidIndex(ChannelInfo->ChannelIndex))
		{
			AddError(TEXT("The row section does not have the control's channels"));
			return false;
		}
		Channels[ChannelInfo->ChannelIndex]->AddLinearKey(Tick, 30.0f);
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
		const double BeforeCreate[3] = { EvalX(Fixture, 0), EvalX(Fixture, 10), EvalX(Fixture, 20) };
		TestEqual(TEXT("The additive row adds 30 at frame 10"), BeforeCreate[1], 50.0, 0.01);

		Sequencer->EmptySelection();
		Sequencer->SelectTrack(Fixture.Track);
		Errors = CaptureScriptErrors([&bCreated]() { bCreated = UControlRigSequencerEditorLibrary::CreateAnimLayersFromSelectedTracks(); });
		TestTrue(TEXT("A track with an additive row creates layers"), bCreated);
		if (!TestEqual(TEXT("Creating layers from an additive row raises nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
		TestEqual(TEXT("The additive row becomes a layer above the Base layer"), UControlRigSequencerEditorLibrary::GetAnimLayers(false).Num(), 2);
		TestTrue(TEXT("The created layer is additive"), UControlRigSequencerEditorLibrary::GetAnimLayers(false).Num() == 2
			&& UControlRigSequencerEditorLibrary::GetAnimLayerProperties(1).Type == EControlRigAnimLayerType::Additive);
		TestTrue(TEXT("The created layer holds the row's key"), FMath::IsNearlyEqual(LayerKeyAt(Fixture, 1, 10).Get(0.0), 30.0, 0.01));
		bool bValuesKept = true;
		for (int32 Index = 0; Index < Frames.Num(); ++Index)
		{
			bValuesKept &= TestEqual(FString::Printf(TEXT("Creating layers keeps the value at frame %d"), Frames[Index]), EvalX(Fixture, Frames[Index]), BeforeCreate[Index], 0.01);
		}
		if (!bValuesKept)
		{
			AddInfo(FString::Printf(TEXT("[created layers] %s"), *DescribeLayers(Fixture, Frames)));
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
