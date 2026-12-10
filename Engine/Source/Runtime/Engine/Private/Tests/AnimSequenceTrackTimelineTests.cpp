// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceTransformProviderData.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

// Motion vector timeline tests.
//
// Drives the game-side track requests and the render-side track state frame by frame with a controlled clock, and
// checks the property motion vectors depend on: the previous-frame pose the renderer evaluates on frame N (used when
// previous transforms must be re-evaluated) is the pose it displayed on frame N - 1. Poses are compared at sample
// level (sequence, effective weight, wrapped position), which fully determines the GPU evaluation.

namespace UE::AnimSequenceTransformProvider::Tests::Timeline
{
	constexpr float PositionTolerance = 1.0e-3f;
	constexpr float WeightTolerance = 2.0e-3f;
	constexpr float MinSampleWeight = 1.0e-4f;
	constexpr double DefaultStartTime = 10.0;

	struct FSampleValue
	{
		int32 SequenceIndex = INDEX_NONE;
		float Weight = 0.0f;
		float Position = 0.0f;
		float Length = 0.0f;
		bool bLoop = false;
	};

	struct FLayerValue
	{
		TArray<FSampleValue, TInlineAllocator<6>> Samples;
		float LayerWeight = 0.0f;
		bool bPoseMirrored = false;
	};

	struct FTrackValue
	{
		TArray<FLayerValue, TInlineAllocator<2>> Layers;
	};

	static float GetCircularDistance(const FSampleValue& A, const FSampleValue& B)
	{
		const float Distance = FMath::Abs(A.Position - B.Position);
		const bool bWraps = A.bLoop && B.bLoop && A.Length > 0.0f && A.Length == B.Length;
		return bWraps ? FMath::Min(Distance, A.Length - Distance) : Distance;
	}

	static FString DescribeLayer(const FLayerValue& Layer)
	{
		FString Result = FString::Printf(TEXT("{LayerWeight %.3f, Mirrored %d, Samples"), Layer.LayerWeight, Layer.bPoseMirrored ? 1 : 0);
		for (const FSampleValue& Sample : Layer.Samples)
		{
			Result += FString::Printf(TEXT(" [Seq %d, W %.4f, Pos %.4f]"), Sample.SequenceIndex, Sample.Weight, Sample.Position);
		}
		return Result + TEXT("}");
	}

	class FTimelineHarness
	{
	public:
		FTimelineHarness(FAutomationTestBase& InTest, const TCHAR* InScenarioName, TArray<float> InSequenceLengths, int32 InNumLayers, double InStartTime = DefaultStartTime)
			: Test(InTest)
			, ScenarioName(InScenarioName)
			, SequenceLengths(MoveTemp(InSequenceLengths))
			, Time(InStartTime)
		{
			GamePools.SetNum(InNumLayers);
		}

		int32 AllocateTrack()
		{
			const FAnimSequenceTrackPackedData DefaultData{};
			const int32 TrackIndex = GamePools[0].AllocateTrack(DefaultData);
			for (int32 LayerIndex = 1; LayerIndex < GamePools.Num(); ++LayerIndex)
			{
				GamePools[LayerIndex].AllocateTrackAt(TrackIndex, DefaultData);
			}
			return TrackIndex;
		}

		void DeallocateTrack(int32 TrackIndex)
		{
			for (FAnimSequenceTrackPool& Pool : GamePools)
			{
				Pool.DeallocateTrack(TrackIndex);
			}
		}

		// Blend space index 0 blends two sequences along X in [0, 1].
		void SetBlendSpaceSequences(int32 SequenceA, int32 SequenceB)
		{
			BlendSpaceSequences[0] = SequenceA;
			BlendSpaceSequences[1] = SequenceB;
		}

		// Like editing the blend space asset: tracks pick it up when their samples are next resolved.
		void SetBlendSpaceLegacyCycleLength(bool bInLegacyCycleLength)
		{
			bBlendSpaceLegacyCycleLength = bInLegacyCycleLength;
		}

		/////////////////////////////////////////////////////////////////////////////////////////////
		// Game-side setters. Each mirrors the request edit made by the matching
		// UAnimSequenceTransformProviderDataInstance setter.

		void SetAutoPlayData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackAutoPlayData& Data)
		{
			GamePools[LayerIndex].UpdateTrack(TrackIndex, FAnimSequenceTrackPackedData::Pack(Data, GetSetterTime()));
		}

		void SetManualData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackManualData& Data)
		{
			GamePools[LayerIndex].UpdateTrack(TrackIndex, FAnimSequenceTrackPackedData::Pack(Data, SequenceLengths[Data.SequenceIndex]));
		}

		void SetBlendSpaceData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackBlendSpaceData& Data)
		{
			FAnimSequenceTrackPackedData PackedData = FAnimSequenceTrackPackedData::Pack(Data, GetSetterTime());
			ResolveBlendSpaceSamples(PackedData);
			GamePools[LayerIndex].UpdateTrack(TrackIndex, PackedData);
		}

		void SetManualPosition(int32 TrackIndex, int32 LayerIndex, float Position)
		{
			FAnimSequenceTrackPackedData& Data = GamePools[LayerIndex].GetData(TrackIndex);
			const float Length = SequenceLengths[Data.GetSequenceIndex()];
			Data.SetManualPosition(FAnimSequenceTrackPackedData::WrapPosition(Data.GetLoopMode(), Position, Length));
			GamePools[LayerIndex].SetDirty(TrackIndex);
		}

		void SetPlayRate(int32 TrackIndex, int32 LayerIndex, float PlayRate)
		{
			FAnimSequenceTrackPackedData& Data = GamePools[LayerIndex].GetData(TrackIndex);
			Data.SetPlayRate(PlayRate, GetSetterTime());
			GamePools[LayerIndex].SetDirty(TrackIndex);
		}

		void SetLoopMode(int32 TrackIndex, int32 LayerIndex, EAnimSequenceTrackLoopMode LoopMode)
		{
			FAnimSequenceTrackPackedData& Data = GamePools[LayerIndex].GetData(TrackIndex);
			const float Length = Data.IsBlendSpace()
				? UE::AnimSequenceTrack::GetBlendSpaceCycleLength(Data, [this](uint16 SequenceIndex) { return GetSequenceLength(SequenceIndex); })
				: SequenceLengths[Data.GetSequenceIndex()];
			Data.SetLoopMode(LoopMode, GetSetterTime(), Length);
			GamePools[LayerIndex].SetDirty(TrackIndex);
		}

		void SetBlendSpacePosition(int32 TrackIndex, int32 LayerIndex, float X)
		{
			GamePools[LayerIndex].GetData(TrackIndex).SetBlendSpacePosition(FVector2f(X, 0.0f));
			GamePools[LayerIndex].SetDirty(TrackIndex);
		}

		void SetTrackMirrored(int32 TrackIndex, bool bMirrored)
		{
			GamePools[0].GetData(TrackIndex).SetPoseMirrored(bMirrored);
			GamePools[0].SetDirty(TrackIndex);
		}

		void SetLayerWeight(int32 TrackIndex, int32 LayerIndex, float Weight)
		{
			GamePools[LayerIndex].GetData(TrackIndex).SetLayerWeight(Weight);
			GamePools[LayerIndex].SetDirty(TrackIndex);
		}

		/////////////////////////////////////////////////////////////////////////////////////////////
		// Frame loop

		void BeginFrame(float InDeltaTime)
		{
			DeltaTime = InDeltaTime;
			Time += InDeltaTime;
			ExpectedMismatches.Reset();
		}

		// Documented exception: the previous pose of this track layer must differ from the displayed one on this frame.
		void ExpectPreviousMismatch(int32 TrackIndex, int32 LayerIndex = 0)
		{
			ExpectedMismatches.Add(TPair<int32, int32>(TrackIndex, LayerIndex));
		}

		// Renders the current frame before this frame's changes are submitted, as a scene capture during tick does.
		void RenderWithoutComparing()
		{
			RenderData.BeginEvaluation(Time, static_cast<uint64>(FrameIndex));
		}

		// Sends the changes made so far to the render side without evaluating a frame.
		void SubmitWithoutEvaluation()
		{
			SubmitChanges();
		}

		void EndFrame()
		{
			SubmitChanges();
			RenderData.BeginEvaluation(Time, static_cast<uint64>(FrameIndex));
			SourceSequencesRead.Reset();

			TSet<int32> ActiveTracks;
			RenderData.GetLayers()[0].Tracks.EnumerateActiveTracks([&](int32 TrackIndex)
			{
				ActiveTracks.Add(TrackIndex);

				const FTrackValue Current = EvaluateTrack(TrackIndex, false);
				const bool bHasPrevious = RenderData.HasPreviousPose(TrackIndex);
				const FTrackValue Previous = bHasPrevious ? EvaluateTrack(TrackIndex, true) : Current;

				const bool bCurrent = false;
				AddSourceSequencesRead(TrackIndex, bCurrent);
				if (bHasPrevious)
				{
					const bool bPrevious = true;
					AddSourceSequencesRead(TrackIndex, bPrevious);
				}

				const FTrackValue* Displayed = LastDisplayed.Find(TrackIndex);

				if (bHasPrevious && !Displayed && FrameIndex > 0)
				{
					++NumMismatches;
					Test.AddError(FString::Printf(TEXT("[%s] frame %d track %d: previous pose for a track that was not displayed"), ScenarioName, FrameIndex, TrackIndex));
				}
				else if (bHasPrevious && Displayed)
				{
					ComparePoses(TrackIndex, Previous, *Displayed);
				}
				else if (HasExpectedMismatchOnAnyLayer(TrackIndex))
				{
					++NumMismatches;
					Test.AddError(FString::Printf(TEXT("[%s] frame %d track %d: expected a previous pose mismatch, but nothing was compared"), ScenarioName, FrameIndex, TrackIndex));
				}

				LastDisplayed.Add(TrackIndex, Current);
			});

			for (auto It = LastDisplayed.CreateIterator(); It; ++It)
			{
				if (!ActiveTracks.Contains(It.Key()))
				{
					It.RemoveCurrent();
				}
			}

			++FrameIndex;
		}

		int32 GetNumComparisons() const
		{
			return NumComparisons;
		}

		int32 GetNumMismatches() const
		{
			return NumMismatches;
		}

		int32 GetNumExpectedMismatches() const
		{
			return NumExpectedMismatches;
		}

		int32 GetNumBlendStates() const
		{
			return RenderData.GetNumBlendStates();
		}

		// Queried before the evaluation of the current frame.
		const FAnimSequenceTrackBlendState* FindBlendFromSequence(int32 SequenceIndex) const
		{
			return RenderData.FindBlendFromSequence(SequenceIndex, static_cast<uint64>(FrameIndex));
		}

		// Whether the last evaluation read a blend Source that plays the sequence index.
		bool WasSourceSequenceRead(int32 SequenceIndex) const
		{
			return SourceSequencesRead.Contains(SequenceIndex);
		}

		void RemoveLastLayer()
		{
			GamePools.Pop();
		}

	private:
		// Mirrors UAnimSequenceTransformProviderData::GetPreviousWorldTime.
		double GetSetterTime() const
		{
			return Time - DeltaTime;
		}

		float GetSequenceLength(uint16 SequenceIndex) const
		{
			return SequenceLengths.IsValidIndex(SequenceIndex) ? SequenceLengths[SequenceIndex] : 0.0f;
		}

		void ResolveBlendSpaceSamples(FAnimSequenceTrackPackedData& Data) const
		{
			const float X = FMath::Clamp(Data.GetBlendSpacePosition().X, 0.0f, 1.0f);
			Data.SetNumSamples(2);
			Data.SetLegacyCycleLength(bBlendSpaceLegacyCycleLength);
			Data.SetSampleData(0, static_cast<uint16>(BlendSpaceSequences[0]), FFloat16(1.0f - X));
			Data.SetSampleData(1, static_cast<uint16>(BlendSpaceSequences[1]), FFloat16(X));
		}

		void SubmitChanges()
		{
			for (FAnimSequenceTrackPool& Pool : GamePools)
			{
				Pool.EnumerateActiveTracks([&](int32 TrackIndex)
				{
					if (Pool.IsDirtyIndex(TrackIndex) && Pool.GetData(TrackIndex).IsBlendSpace())
					{
						// Mirrors UAnimSequenceTransformProviderDataInstance::SubmitChanges.
						FAnimSequenceTrackPackedData& Data = Pool.GetData(TrackIndex);
						const FAnimSequenceTrackPackedData Displayed = Data;
						ResolveBlendSpaceSamples(Data);
						UE::AnimSequenceTrack::ReanchorBlendSpace(Data, Displayed, GetSetterTime(), [this](uint16 SequenceIndex) { return GetSequenceLength(SequenceIndex); });
					}
				});
			}

			TArray<FAnimSequenceTrackPool::FPatch> Patches;
			TArray<FAnimSequenceTransformProviderRenderLayer> Layers;
			for (FAnimSequenceTrackPool& Pool : GamePools)
			{
				Patches.Add(Pool.Finalize([](FAnimSequenceTrackPackedData& Data)
				{
					Data.ResetPatchFlags();
				}));
				Layers.AddDefaulted();
			}

			RenderData.Patch(MoveTemp(Patches), MoveTemp(Layers), GetSetterTime());
		}

		/////////////////////////////////////////////////////////////////////////////////////////////
		// Render-side evaluation, as the renderer's WriteTrackLayers consumes it.

		void AddSourceSequencesRead(int32 TrackIndex, bool bPrevious)
		{
			for (int32 LayerIndex = 0; LayerIndex < RenderData.GetNumLayers(); ++LayerIndex)
			{
				const FAnimSequenceTrackBlendState* BlendState = RenderData.IsTrackActive(TrackIndex, LayerIndex) ? RenderData.FindBlendState(TrackIndex, LayerIndex) : nullptr;
				if (!BlendState)
				{
					continue;
				}

				const FAnimSequenceTrackEvaluation Evaluation = RenderData.EvaluateTrack(TrackIndex, LayerIndex, bPrevious);
				for (int32 RequestIndex = 0; RequestIndex < Evaluation.NumRequests; ++RequestIndex)
				{
					const FAnimSequenceTrackPackedData& Request = *Evaluation.Requests[RequestIndex];
					if (&Request != &BlendState->Source)
					{
						continue;
					}

					if (!Request.IsBlendSpace())
					{
						SourceSequencesRead.AddUnique(Request.GetSequenceIndex());
						continue;
					}

					for (uint32 SampleIndex = 0; SampleIndex < Request.GetNumSamples(); ++SampleIndex)
					{
						SourceSequencesRead.AddUnique(Request.GetSampleSequenceIndex(SampleIndex));
					}
				}
			}
		}

		FTrackValue EvaluateTrack(int32 TrackIndex, bool bPrevious) const
		{
			FTrackValue Result;
			for (int32 LayerIndex = 0; LayerIndex < RenderData.GetNumLayers(); ++LayerIndex)
			{
				FLayerValue& Layer = Result.Layers.AddDefaulted_GetRef();
				if (!RenderData.IsTrackActive(TrackIndex, LayerIndex))
				{
					continue;
				}

				const FAnimSequenceTrackEvaluation Evaluation = RenderData.EvaluateTrack(TrackIndex, LayerIndex, bPrevious);
				for (int32 RequestIndex = 0; RequestIndex < Evaluation.NumRequests; ++RequestIndex)
				{
					const float RoleWeight = Evaluation.NumRequests == 1 ? 1.0f : (RequestIndex == 0 ? 1.0f - Evaluation.BlendWeight : Evaluation.BlendWeight);
					AppendRequestSamples(Layer, *Evaluation.Requests[RequestIndex], Evaluation.TimePositions[RequestIndex], RoleWeight);
				}

				Layer.LayerWeight = Evaluation.LayerWeight;
				Layer.bPoseMirrored = LayerIndex == 0 && Evaluation.bPoseMirrored;
			}
			return Result;
		}

		/////////////////////////////////////////////////////////////////////////////////////////////

		void AppendRequestSamples(FLayerValue& Layer, const FAnimSequenceTrackPackedData& Request, double RawTime, float RoleWeight) const
		{
			const float CycleLength = Request.IsBlendSpace()
				? UE::AnimSequenceTrack::GetBlendSpaceCycleLength(Request, [this](uint16 SequenceIndex) { return GetSequenceLength(SequenceIndex); })
				: 0.0f;

			const auto AddSample = [&](int32 SequenceIndex, float Weight)
			{
				const float EffectiveWeight = RoleWeight * Weight;
				if (EffectiveWeight < MinSampleWeight || !SequenceLengths.IsValidIndex(SequenceIndex))
				{
					return;
				}

				FSampleValue& Sample = Layer.Samples.AddDefaulted_GetRef();
				Sample.SequenceIndex = SequenceIndex;
				Sample.Weight = EffectiveWeight;
				Sample.Length = SequenceLengths[SequenceIndex];
				Sample.bLoop = Request.GetLoopMode() == EAnimSequenceTrackLoopMode::Loop;
				const double SampleTime = Request.IsBlendSpace() ? UE::AnimSequenceTrack::GetBlendSpaceSampleTime(Request, RawTime, CycleLength, Sample.Length) : RawTime;
				Sample.Position = FAnimSequenceTrackPackedData::WrapPosition(Request.GetLoopMode(), SampleTime, Sample.Length);
			};

			if (Request.IsBlendSpace())
			{
				for (uint32 SampleIndex = 0; SampleIndex < Request.GetNumSamples(); ++SampleIndex)
				{
					AddSample(Request.GetSampleSequenceIndex(SampleIndex), Request.GetSampleWeight(SampleIndex).GetFloat());
				}
			}
			else
			{
				AddSample(Request.GetSequenceIndex(), 1.0f);
			}
		}

		static void MergeAndSort(FLayerValue& Layer)
		{
			Layer.Samples.Sort([](const FSampleValue& A, const FSampleValue& B)
			{
				return A.SequenceIndex != B.SequenceIndex ? A.SequenceIndex < B.SequenceIndex : A.Position < B.Position;
			});

			// Pairwise, since samples on both sides of a loop boundary are close but not adjacent after sorting.
			for (int32 Index = 0; Index < Layer.Samples.Num(); ++Index)
			{
				for (int32 OtherIndex = Layer.Samples.Num() - 1; OtherIndex > Index; --OtherIndex)
				{
					const FSampleValue& Other = Layer.Samples[OtherIndex];
					if (Layer.Samples[Index].SequenceIndex == Other.SequenceIndex && GetCircularDistance(Layer.Samples[Index], Other) <= PositionTolerance)
					{
						Layer.Samples[Index].Weight += Other.Weight;
						Layer.Samples.RemoveAt(OtherIndex);
					}
				}
			}
		}

		bool HasExpectedMismatchOnAnyLayer(int32 TrackIndex) const
		{
			for (const TPair<int32, int32>& Expected : ExpectedMismatches)
			{
				if (Expected.Key == TrackIndex)
				{
					return true;
				}
			}
			return false;
		}

		void ComparePoses(int32 TrackIndex, FTrackValue Previous, FTrackValue Displayed)
		{
			++NumComparisons;

			for (int32 LayerIndex = 0; LayerIndex < Previous.Layers.Num(); ++LayerIndex)
			{
				const bool bExpectMismatch = ExpectedMismatches.Contains(TPair<int32, int32>(TrackIndex, LayerIndex));
				FLayerValue& PreviousLayer = Previous.Layers[LayerIndex];
				FLayerValue& DisplayedLayer = Displayed.Layers[LayerIndex];
				MergeAndSort(PreviousLayer);
				MergeAndSort(DisplayedLayer);

				bool bMatch = PreviousLayer.Samples.Num() == DisplayedLayer.Samples.Num()
					&& PreviousLayer.bPoseMirrored == DisplayedLayer.bPoseMirrored
					&& FMath::IsNearlyEqual(PreviousLayer.LayerWeight, DisplayedLayer.LayerWeight, WeightTolerance);

				for (int32 SampleIndex = 0; bMatch && SampleIndex < PreviousLayer.Samples.Num(); ++SampleIndex)
				{
					const FSampleValue& A = PreviousLayer.Samples[SampleIndex];
					const FSampleValue& B = DisplayedLayer.Samples[SampleIndex];
					bMatch = A.SequenceIndex == B.SequenceIndex
						&& FMath::IsNearlyEqual(A.Weight, B.Weight, WeightTolerance)
						&& GetCircularDistance(A, B) <= PositionTolerance;
				}

				if (bExpectMismatch)
				{
					++NumExpectedMismatches;
				}

				if (bMatch == bExpectMismatch)
				{
					++NumMismatches;
					Test.AddError(FString::Printf(TEXT("[%s] frame %d track %d layer %d: %s previous %s, displayed %s"),
						ScenarioName, FrameIndex, TrackIndex, LayerIndex, bExpectMismatch ? TEXT("expected a mismatch,") : TEXT("mismatch,"),
						*DescribeLayer(PreviousLayer), *DescribeLayer(DisplayedLayer)));
				}
			}
		}

		FAutomationTestBase& Test;
		const TCHAR* ScenarioName;
		TArray<float> SequenceLengths;
		int32 BlendSpaceSequences[2] = { 0, 1 };
		bool bBlendSpaceLegacyCycleLength = false;

		TArray<FAnimSequenceTrackPool> GamePools;
		FAnimSequenceTransformProviderRenderData RenderData;

		TMap<int32, FTrackValue> LastDisplayed;
		TSet<TPair<int32, int32>> ExpectedMismatches;
		TArray<int32> SourceSequencesRead;

		double Time = DefaultStartTime;
		float DeltaTime = 0.0f;
		int32 FrameIndex = 0;
		int32 NumComparisons = 0;
		int32 NumMismatches = 0;
		int32 NumExpectedMismatches = 0;
	};

	using FScript = TFunction<void(FTimelineHarness& Harness, int32 Frame)>;

	struct FScenario
	{
		const TCHAR* Name = nullptr;
		int32 NumLayers = 1;
		int32 NumFrames = 90;
		FScript Script;
		TFunction<float(int32 Frame)> GetDeltaTime;
		double StartTime = DefaultStartTime;
	};

	// Uneven frame times catch code that assumes a fixed step.
	static float GetDefaultDeltaTime(int32 Frame)
	{
		return (Frame % 3 == 2) ? 1.0f / 30.0f : 1.0f / 60.0f;
	}

	static FAnimSequenceTrackAutoPlayData MakeAutoPlay(int32 SequenceIndex, float BlendTime = 0.0f, float PlayRate = 1.0f, EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop)
	{
		FAnimSequenceTrackAutoPlayData Data;
		Data.SequenceIndex = SequenceIndex;
		Data.BlendTime = BlendTime;
		Data.PlayRate = PlayRate;
		Data.LoopMode = LoopMode;
		return Data;
	}

	static FAnimSequenceTrackManualData MakeManual(int32 SequenceIndex, float Position, float BlendTime = 0.0f)
	{
		FAnimSequenceTrackManualData Data;
		Data.SequenceIndex = SequenceIndex;
		Data.Position = Position;
		Data.BlendTime = BlendTime;
		return Data;
	}

	static FAnimSequenceTrackBlendSpaceData MakeBlendSpace(float X, float BlendTime = 0.0f, float PlayRate = 1.0f)
	{
		FAnimSequenceTrackBlendSpaceData Data;
		Data.BlendSpaceIndex = 0;
		Data.BlendPosition = FVector2f(X, 0.0f);
		Data.BlendTime = BlendTime;
		Data.PlayRate = PlayRate;
		return Data;
	}

	static TArray<FScenario> BuildScenarios()
	{
		TArray<FScenario> Scenarios;
		const auto Add = [&Scenarios](const TCHAR* Name, FScript Script, int32 NumLayers = 1, TFunction<float(int32)> GetDeltaTime = GetDefaultDeltaTime)
		{
			Scenarios.Add(FScenario{ Name, NumLayers, 90, MoveTemp(Script), MoveTemp(GetDeltaTime) });
		};

		Add(TEXT("AutoPlaySteady"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
		});

		Add(TEXT("AutoPlayClampPastEnd"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(1, 0.0f, 2.0f, EAnimSequenceTrackLoopMode::Clamp));
			}
		});

		Add(TEXT("PlayRateEveryFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			H.SetPlayRate(0, 0, 1.0f + 0.75f * FMath::Sin(Frame * 0.4f));
		});

		Add(TEXT("PlayRateNegativeAndZero"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame % 20 == 10)
			{
				H.SetPlayRate(0, 0, (Frame / 20) % 2 == 0 ? -1.5f : 0.0f);
			}
		});

		Add(TEXT("LoopModeChange"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(1, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Clamp));
			}
			if (Frame == 60)
			{
				H.SetLoopMode(0, 0, EAnimSequenceTrackLoopMode::Loop);
			}
		});

		Add(TEXT("ManualScrubEveryFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetManualData(H.AllocateTrack(), 0, MakeManual(0, 0.0f));
			}
			H.SetManualPosition(0, 0, 0.3f * Frame * Frame / 90.0f);
		});

		Add(TEXT("ManualScrubTwicePerFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetManualData(H.AllocateTrack(), 0, MakeManual(0, 0.0f));
			}
			H.SetManualPosition(0, 0, 0.02f * Frame + 0.5f);
			H.SetManualPosition(0, 0, 0.03f * Frame);
		});

		Add(TEXT("ManualScrubWithBlendTime"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetManualData(H.AllocateTrack(), 0, MakeManual(0, 0.0f, 0.2f));
			}
			if (Frame % 15 == 5)
			{
				H.SetManualPosition(0, 0, 0.1f * Frame);
			}
		});

		Add(TEXT("BlendSpacePositionEveryFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetBlendSpaceSequences(0, 1);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, MakeBlendSpace(0.0f));
			}
			H.SetBlendSpacePosition(0, 0, 0.5f + 0.5f * FMath::Sin(Frame * 0.2f));
		});

		// Position updates replace the request instantly regardless of the blend time, so they never interrupt a blend.
		Add(TEXT("BlendSpacePositionEveryFrameWithBlendTime"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetBlendSpaceSequences(0, 1);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, MakeBlendSpace(0.0f, 0.25f));
			}
			H.SetBlendSpacePosition(0, 0, 0.5f + 0.5f * FMath::Sin(Frame * 0.2f));
		});

		Add(TEXT("ManualScrubEveryFrameWithBlendTime"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetManualData(H.AllocateTrack(), 0, MakeManual(0, 0.0f, 0.2f));
			}
			H.SetManualPosition(0, 0, 0.013f * Frame);
		});

		Add(TEXT("PositionUpdateDuringBlend"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetBlendSpaceSequences(0, 1);
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(2));
			}
			if (Frame == 20)
			{
				H.SetBlendSpaceData(0, 0, MakeBlendSpace(0.2f, 0.5f));
			}
			if (Frame == 30)
			{
				H.SetBlendSpacePosition(0, 0, 0.6f);
			}
		});

		Add(TEXT("ScrubDuringClipSwitch"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetManualData(H.AllocateTrack(), 0, MakeManual(0, 0.2f));
			}
			if (Frame == 20)
			{
				H.SetManualData(0, 0, MakeManual(1, 0.1f, 0.3f));
			}
			if (Frame > 20)
			{
				H.SetManualPosition(0, 0, 0.1f + 0.01f * (Frame - 20));
			}
		});

		Add(TEXT("LayerWeightEveryFrameDuringBlend"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 20)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1, 0.5f));
			}
			if (Frame > 20)
			{
				H.SetLayerWeight(0, 0, 0.5f + 0.5f * FMath::Sin(Frame * 0.3f));
			}
		});

		// A second batch before the renderer evaluates: an activation must not gain a previous pose, and a track patched
		// twice has no reproducible previous pose.
		Add(TEXT("SecondSubmitBeforeEvaluation"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(1));
			}
			if (Frame == 30)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(2));
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1));
				H.SubmitWithoutEvaluation();
				H.SetPlayRate(1, 0, 1.5f);
				H.SetAutoPlayData(0, 0, MakeAutoPlay(2));
			}
		});

		Add(TEXT("BlendSpacePlayRateEveryFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetBlendSpaceSequences(0, 1);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, MakeBlendSpace(0.3f));
			}
			H.SetPlayRate(0, 0, 1.0f + 0.5f * FMath::Cos(Frame * 0.3f));
		});

		Add(TEXT("BlendedReplace"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 20)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1, 0.25f));
			}
		});

		// The Source is past its end and clamped, so re-wrapping it under the new loop mode would jump.
		Add(TEXT("LoopModeChangeDuringBlend"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(1, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Clamp));
			}
			if (Frame == 60)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(2, 0.5f, 1.0f, EAnimSequenceTrackLoopMode::Clamp));
			}
			if (Frame == 66)
			{
				H.SetLoopMode(0, 0, EAnimSequenceTrackLoopMode::Loop);
			}
		});

		// Blend space loop mode changes are instant; the previous pose must still be exact.
		Add(TEXT("BlendSpaceLoopModeChange"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				FAnimSequenceTrackBlendSpaceData BlendSpace = MakeBlendSpace(0.5f);
				BlendSpace.LoopMode = EAnimSequenceTrackLoopMode::Clamp;
				H.SetBlendSpaceSequences(0, 1);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, BlendSpace);
			}
			if (Frame == 70)
			{
				H.SetLoopMode(0, 0, EAnimSequenceTrackLoopMode::Loop);
			}
		});

		// Instant changes while time is frozen: later frames must see the new request as displayed.
		Add(TEXT("InstantChangesWhilePaused"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
				H.SetManualData(H.AllocateTrack(), 0, MakeManual(1, 0.2f));
			}
			if (Frame == 30)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(2));
				H.SetManualPosition(1, 0, 0.5f);
			}
			if (Frame == 35)
			{
				H.SetTrackMirrored(1, true);
				H.SetPlayRate(0, 0, 1.5f);
			}
		}, 1, [](int32 Frame)
		{
			return (Frame >= 25 && Frame < 50) ? 0.0f : 1.0f / 60.0f;
		});

		Add(TEXT("ManualClampToLoopAtEnd"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				FAnimSequenceTrackManualData Manual = MakeManual(1, 0.9f);
				Manual.LoopMode = EAnimSequenceTrackLoopMode::Clamp;
				H.SetManualData(H.AllocateTrack(), 0, Manual);
			}
			if (Frame == 40)
			{
				H.SetLoopMode(0, 0, EAnimSequenceTrackLoopMode::Loop);
			}
		});

		// A scene capture rendered during tick evaluates the frame before its changes arrive; the main render follows.
		Add(TEXT("PatchBetweenRendersOfOneFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 30)
			{
				H.RenderWithoutComparing();
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1));
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(2));
			}
		});

		Add(TEXT("MirrorToggleDuringBlend"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 20)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1, 0.5f));
			}
			if (Frame == 30 || Frame == 31 || Frame == 40)
			{
				H.SetTrackMirrored(0, Frame != 40);
			}
		});

		Add(TEXT("InstantReplace"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame % 30 == 20)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay((Frame / 30) % 2 == 0 ? 1 : 0));
			}
		});

		Add(TEXT("PlayRateDuringBlend"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 20)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1, 0.5f));
			}
			if (Frame > 20 && Frame < 50)
			{
				H.SetPlayRate(0, 0, 0.5f + 0.02f * Frame);
			}
		});

		Add(TEXT("BlendInterrupt"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 20)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1, 0.5f));
			}
			if (Frame == 30)
			{
				// Interrupting a blend drops its Source; the displayed mix at the anchor is not reproducible.
				H.SetAutoPlayData(0, 0, MakeAutoPlay(2, 0.5f));
				H.ExpectPreviousMismatch(0);
			}
		});

		Add(TEXT("MirrorToggle"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame % 25 == 10)
			{
				H.SetTrackMirrored(0, (Frame / 25) % 2 == 0);
			}
		});

		Add(TEXT("LayerWeightChange"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				const int32 TrackIndex = H.AllocateTrack();
				H.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0));
				H.SetAutoPlayData(TrackIndex, 1, MakeAutoPlay(1));
			}
			H.SetLayerWeight(0, 1, 0.5f + 0.5f * FMath::Sin(Frame * 0.25f));
		}, 2);

		Add(TEXT("ActivationAndRelease"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 30)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(1, 0.3f));
			}
			if (Frame == 60)
			{
				H.DeallocateTrack(1);
			}
			if (Frame == 70)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(2, 0.3f));
			}
		});

		Add(TEXT("PausedWithChanges"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetAutoPlayData(H.AllocateTrack(), 0, MakeAutoPlay(0));
			}
			if (Frame == 30)
			{
				H.SetAutoPlayData(0, 0, MakeAutoPlay(1, 0.25f));
			}
			if (Frame == 45)
			{
				H.SetPlayRate(0, 0, 2.0f);
			}
		}, 1, [](int32 Frame)
		{
			return (Frame >= 25 && Frame < 50) ? 0.0f : 1.0f / 60.0f;
		});

		// Samples of 4 s and 2.5 s: every blend position change changes the cycle length.
		Add(TEXT("BlendSpaceUnequalLengthsPositionEveryFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetBlendSpaceSequences(3, 4);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, MakeBlendSpace(0.0f));
			}
			H.SetBlendSpacePosition(0, 0, 0.5f + 0.5f * FMath::Sin(Frame * 0.2f));
		});

		Add(TEXT("BlendSpaceWeightChangeMidCycle"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetBlendSpaceSequences(3, 4);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, MakeBlendSpace(0.1f, 0.0f, 1.5f));
			}
			if (Frame == 40)
			{
				H.SetBlendSpacePosition(0, 0, 0.9f);
			}
			if (Frame == 41)
			{
				H.SetPlayRate(0, 0, -0.5f);
				H.SetBlendSpacePosition(0, 0, 0.4f);
			}
		});

		Add(TEXT("BlendSpaceUnequalLengthsClampToLoopPastEnd"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				FAnimSequenceTrackBlendSpaceData BlendSpace = MakeBlendSpace(0.5f, 0.0f, 4.0f);
				BlendSpace.LoopMode = EAnimSequenceTrackLoopMode::Clamp;
				H.SetBlendSpaceSequences(3, 4);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, BlendSpace);
			}
			if (Frame == 60)
			{
				H.SetLoopMode(0, 0, EAnimSequenceTrackLoopMode::Loop);
			}
		});

		Add(TEXT("BlendSpaceLegacyCycleLengthPositionEveryFrame"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				H.SetBlendSpaceSequences(3, 4);
				H.SetBlendSpaceLegacyCycleLength(true);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, MakeBlendSpace(0.0f));
			}
			if (Frame == 45)
			{
				H.SetBlendSpaceLegacyCycleLength(false);
			}
			H.SetBlendSpacePosition(0, 0, 0.5f + 0.5f * FMath::Sin(Frame * 0.2f));
		});

		// Tracks that have played for twenty hours: a play rate change must not jump from float rounding.
		Add(TEXT("PlayRateEveryFrameAfterTwentyHours"), [](FTimelineHarness& H, int32 Frame)
		{
			if (Frame == 0)
			{
				FAnimSequenceTrackAutoPlayData AutoPlay = MakeAutoPlay(2);
				AutoPlay.Position = 72000.0f;
				H.SetAutoPlayData(H.AllocateTrack(), 0, AutoPlay);

				FAnimSequenceTrackBlendSpaceData BlendSpace = MakeBlendSpace(0.4f);
				BlendSpace.Position = 72000.0f;
				H.SetBlendSpaceSequences(0, 1);
				H.SetBlendSpaceData(H.AllocateTrack(), 0, BlendSpace);
			}
			const bool bPaused = Frame % 7 < 2;
			H.SetPlayRate(0, 0, bPaused ? 0.0f : 1.0f + 0.5f * FMath::Sin(Frame * 0.2f));
			H.SetPlayRate(1, 0, bPaused ? 0.0f : 1.0f + 0.5f * FMath::Cos(Frame * 0.2f));
		});
		Scenarios.Last().StartTime = 72000.0;

		return Scenarios;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTrackMotionVectorTimelineTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.MotionVectorTimeline",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackMotionVectorTimelineTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider::Tests::Timeline;

	const TArray<float> SequenceLengths = { 1.0f, 0.8f, 1.3f, 4.0f, 2.5f };

	for (const FScenario& Scenario : BuildScenarios())
	{
		FTimelineHarness Harness(*this, Scenario.Name, SequenceLengths, Scenario.NumLayers, Scenario.StartTime);

		for (int32 Frame = 0; Frame < Scenario.NumFrames; ++Frame)
		{
			Harness.BeginFrame(Scenario.GetDeltaTime(Frame));
			Scenario.Script(Harness, Frame);
			Harness.EndFrame();
		}

		TestTrue(FString::Printf(TEXT("[%s] compared previous poses"), Scenario.Name), Harness.GetNumComparisons() > 0);
		AddInfo(FString::Printf(TEXT("[%s] %d comparisons, %d mismatches, %d documented exceptions"),
			Scenario.Name, Harness.GetNumComparisons(), Harness.GetNumMismatches(), Harness.GetNumExpectedMismatches()));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTrackBlendPoolTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.TrackBlendPool",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackBlendPoolTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider::Tests::Timeline;

	FTimelineHarness Harness(*this, TEXT("TrackBlendPool"), { 1.0f, 0.8f, 1.3f }, 1);
	constexpr float DeltaTime = 1.0f / 60.0f;

	const auto Step = [&Harness](TFunctionRef<void()> Script)
	{
		Harness.BeginFrame(DeltaTime);
		Script();
		Harness.EndFrame();
		return Harness.GetNumBlendStates();
	};

	const auto NoChanges = []
	{
	};

	int32 TrackIndex = INDEX_NONE;
	const int32 NumAfterActivation = Step([&]
	{
		TrackIndex = Harness.AllocateTrack();
		Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0));
	});
	TestEqual(TEXT("Activation allocates no blend"), NumAfterActivation, 0);
	TestEqual(TEXT("Idle track holds no blend"), Step(NoChanges), 0);

	// A 0.1 s blend stays allocated while the current or previous frame can see its Source, then is freed.
	const int32 NumAfterBlendedReplace = Step([&]
	{
		Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(1, 0.1f));
	});
	TestEqual(TEXT("Blended replacement allocates one blend"), NumAfterBlendedReplace, 1);

	int32 FramesAlive = 1;
	while (Step(NoChanges) > 0 && FramesAlive < 30)
	{
		++FramesAlive;
	}
	TestTrue(FString::Printf(TEXT("Blend lives through its duration and one previous frame (%d frames)"), FramesAlive), FramesAlive >= 6 && FramesAlive <= 8);
	TestEqual(TEXT("Finished blend is freed"), Harness.GetNumBlendStates(), 0);

	// A zero-length blend is only needed by the next frame's previous-frame evaluation.
	const int32 NumAfterInstantReplace = Step([&]
	{
		Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(2));
	});
	TestEqual(TEXT("Instant replacement allocates one blend"), NumAfterInstantReplace, 1);
	TestEqual(TEXT("Instant replacement blend is freed after one frame"), Step(NoChanges), 0);

	// Updating the position or layer weight every frame reuses one blend instead of growing the pool.
	Step([&]
	{
		Harness.SetManualData(TrackIndex, 0, MakeManual(0, 0.0f));
	});

	int32 MaxBlendStates = 0;
	for (int32 Frame = 0; Frame < 10; ++Frame)
	{
		const int32 NumBlendStates = Step([&]
		{
			Harness.SetManualPosition(TrackIndex, 0, 0.05f * Frame);
		});
		MaxBlendStates = FMath::Max(MaxBlendStates, NumBlendStates);
	}
	TestEqual(TEXT("Per-frame position updates hold one blend"), MaxBlendStates, 1);

	MaxBlendStates = 0;
	for (int32 Frame = 0; Frame < 10; ++Frame)
	{
		const int32 NumBlendStates = Step([&]
		{
			Harness.SetLayerWeight(TrackIndex, 0, 0.5f + 0.05f * Frame);
		});
		MaxBlendStates = FMath::Max(MaxBlendStates, NumBlendStates);
	}
	TestEqual(TEXT("Per-frame layer weight updates hold one blend"), MaxBlendStates, 1);

	// Deactivating a blending track frees its blend immediately.
	Step([&]
	{
		Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(1, 0.5f));
	});
	const int32 NumAfterDeallocation = Step([&]
	{
		Harness.DeallocateTrack(TrackIndex);
	});
	TestEqual(TEXT("Deallocating a blending track frees its blend"), NumAfterDeallocation, 0);

	TestEqual(TEXT("No unexpected previous pose mismatches"), Harness.GetNumMismatches(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTrackBlendFromSequenceTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.BlendFromSequence",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackBlendFromSequenceTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider::Tests::Timeline;

	constexpr float DeltaTime = 1.0f / 60.0f;
	const TArray<float> SequenceLengths = { 1.0f, 0.8f, 1.3f, 4.0f, 2.5f };

	// The blend Source reads below depend on blending, which the console variable can turn off.
	FTestConsoleVariable BlendingVariable(TEXT("r.AnimSequenceTransformProvider.Blending"));
	BlendingVariable.Set(TEXT("1"));

	// Queries run between the submit and the evaluation of a frame, where the renderer checks released slots.
	// A blend must be found exactly when that evaluation reads its Source.
	const auto StepFrame = [this](FTimelineHarness& Harness, TFunctionRef<void()> Script, int32 SequenceIndex, bool bRenderBeforeSubmit)
	{
		Harness.BeginFrame(DeltaTime);
		if (bRenderBeforeSubmit)
		{
			Harness.RenderWithoutComparing();
		}

		Script();
		Harness.SubmitWithoutEvaluation();
		const bool bFound = Harness.FindBlendFromSequence(SequenceIndex) != nullptr;
		Harness.EndFrame();

		TestEqual(FString::Printf(TEXT("Sequence %d: found exactly when the next evaluation reads it as a blend Source"), SequenceIndex), bFound, Harness.WasSourceSequenceRead(SequenceIndex));
		return bFound;
	};

	const auto Step = [&StepFrame](FTimelineHarness& Harness, TFunctionRef<void()> Script, int32 SequenceIndex)
	{
		const bool bRenderBeforeSubmit = false;
		return StepFrame(Harness, Script, SequenceIndex, bRenderBeforeSubmit);
	};

	const auto NoChanges = []
	{
	};

	{
		FTimelineHarness Harness(*this, TEXT("BlendFromSequence"), SequenceLengths, 1);
		int32 TrackIndex = INDEX_NONE;
		const bool bFoundOnActivation = Step(Harness, [&]
		{
			TrackIndex = Harness.AllocateTrack();
			Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0));
		}, 0);
		TestFalse(TEXT("A track without a blend does not blend from its sequence"), bFoundOnActivation);

		const bool bFoundOnBlend = Step(Harness, [&]
		{
			Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(1, 0.1f));
		}, 0);
		TestTrue(TEXT("A blend is found from its Source sequence"), bFoundOnBlend);

		const FAnimSequenceTrackBlendState* BlendState = Harness.FindBlendFromSequence(0);
		TestTrue(TEXT("The blend names its track and layer"), BlendState && BlendState->TrackIndex == static_cast<uint32>(TrackIndex) && BlendState->LayerIndex == 0);
		TestNull(TEXT("A blend is not found from its Target sequence"), Harness.FindBlendFromSequence(1));
		TestNull(TEXT("A blend is not found from an unrelated sequence"), Harness.FindBlendFromSequence(2));

		int32 NumFrames = 0;
		bool bFound = true;
		while (bFound && NumFrames < 30)
		{
			bFound = Step(Harness, NoChanges, 0);
			++NumFrames;
		}

		TestFalse(TEXT("A finished blend is not found"), bFound);
	}

	// A render of the frame before its submit makes the next render of that frame keep the earlier previous time.
	{
		FTimelineHarness Harness(*this, TEXT("BlendFromSequenceRenderedBeforeSubmit"), SequenceLengths, 1);
		const bool bRenderBeforeSubmit = true;
		int32 TrackIndex = INDEX_NONE;
		StepFrame(Harness, [&]
		{
			TrackIndex = Harness.AllocateTrack();
			Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0));
		}, 0, bRenderBeforeSubmit);

		StepFrame(Harness, [&]
		{
			Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(1, 0.1f));
		}, 0, bRenderBeforeSubmit);

		int32 NumFrames = 0;
		bool bFound = true;
		while (bFound && NumFrames < 30)
		{
			bFound = StepFrame(Harness, NoChanges, 0, bRenderBeforeSubmit);
			++NumFrames;
		}

		TestFalse(TEXT("A finished blend rendered before submit is not found"), bFound);
	}

	// A zero-duration blend is read only by the previous pose, which a track evaluates only when every active layer has one.
	for (const bool bPatchOtherLayerTwice : { false, true })
	{
		FTimelineHarness Harness(*this, TEXT("ZeroDurationBlendWithOtherLayer"), SequenceLengths, 2);
		int32 TrackIndex = INDEX_NONE;
		Step(Harness, [&]
		{
			TrackIndex = Harness.AllocateTrack();
			Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0));
			Harness.SetAutoPlayData(TrackIndex, 1, MakeAutoPlay(2));
		}, 0);
		Step(Harness, NoChanges, 0);

		Harness.BeginFrame(DeltaTime);
		Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(1));
		if (bPatchOtherLayerTwice)
		{
			Harness.SetAutoPlayData(TrackIndex, 1, MakeAutoPlay(3));
			Harness.SubmitWithoutEvaluation();
			Harness.SetAutoPlayData(TrackIndex, 1, MakeAutoPlay(4));
		}

		Harness.SubmitWithoutEvaluation();
		const bool bFound = Harness.FindBlendFromSequence(0) != nullptr;
		Harness.EndFrame();

		const bool bRead = Harness.WasSourceSequenceRead(0);
		TestEqual(FString::Printf(TEXT("Other layer patched twice %d: found exactly when read"), bPatchOtherLayerTwice), bFound, bRead);
		TestEqual(FString::Printf(TEXT("Other layer patched twice %d: the previous pose reads the Source"), bPatchOtherLayerTwice), bRead, !bPatchOtherLayerTwice);
	}

	// Before the first evaluation, a zero-duration blend left by a second change has no pose that reads its Source.
	{
		FTimelineHarness Harness(*this, TEXT("ZeroDurationBlendBeforeFirstEvaluation"), SequenceLengths, 1);
		Harness.BeginFrame(DeltaTime);
		const int32 TrackIndex = Harness.AllocateTrack();
		Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0));
		Harness.SubmitWithoutEvaluation();

		Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(1));
		Harness.SubmitWithoutEvaluation();
		TestEqual(TEXT("The second change leaves a blend"), Harness.GetNumBlendStates(), 1);
		TestNull(TEXT("A zero-duration blend before the first evaluation is not found"), Harness.FindBlendFromSequence(0));

		Harness.EndFrame();
		TestFalse(TEXT("The first evaluation does not read the zero-duration blend Source"), Harness.WasSourceSequenceRead(0));
	}

	{
		FTimelineHarness Harness(*this, TEXT("BlendFromBlendSpace"), SequenceLengths, 1);
		Harness.SetBlendSpaceSequences(3, 4);
		int32 TrackIndex = INDEX_NONE;
		Step(Harness, [&]
		{
			TrackIndex = Harness.AllocateTrack();
			Harness.SetBlendSpaceData(TrackIndex, 0, MakeBlendSpace(0.5f));
		}, 3);
		Step(Harness, NoChanges, 3);

		Step(Harness, [&]
		{
			Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0, 0.2f));
		}, 3);
		TestNotNull(TEXT("A blend is found from the first blend space sample"), Harness.FindBlendFromSequence(3));
		TestNotNull(TEXT("A blend is found from the second blend space sample"), Harness.FindBlendFromSequence(4));
		TestNull(TEXT("A blend from a blend space is not found from its Target sequence"), Harness.FindBlendFromSequence(0));
	}

	{
		FTimelineHarness Harness(*this, TEXT("BlendOnRemovedLayer"), SequenceLengths, 2);
		int32 TrackIndex = INDEX_NONE;
		Step(Harness, [&]
		{
			TrackIndex = Harness.AllocateTrack();
			Harness.SetAutoPlayData(TrackIndex, 0, MakeAutoPlay(0));
			Harness.SetAutoPlayData(TrackIndex, 1, MakeAutoPlay(2));
		}, 2);

		const bool bFoundOnLayer = Step(Harness, [&]
		{
			Harness.SetAutoPlayData(TrackIndex, 1, MakeAutoPlay(1, 0.5f));
		}, 2);
		TestTrue(TEXT("A blend on the second layer is found"), bFoundOnLayer);

		Harness.BeginFrame(DeltaTime);
		Harness.RemoveLastLayer();
		Harness.SubmitWithoutEvaluation();
		TestEqual(TEXT("The removed layer's blend is still allocated"), Harness.GetNumBlendStates(), 1);
		TestNull(TEXT("A blend of a removed layer is not found"), Harness.FindBlendFromSequence(2));
	}

	return true;
}

namespace UE::AnimSequenceTransformProvider::Tests::BlendSpaceCycle
{
	static const float SequenceLengths[] = { 4.0f, 2.5f, 0.0f, 1.0f, 1.0f };

	static float GetSequenceLength(uint16 SequenceIndex)
	{
		return SequenceIndex < UE_ARRAY_COUNT(SequenceLengths) ? SequenceLengths[SequenceIndex] : 0.0f;
	}

	struct FSampleSpec
	{
		uint16 SequenceIndex = 0;
		float Weight = 0.0f;
	};

	// A resolved blend space request, as the render side stores it.
	static FAnimSequenceTrackPackedData MakeResolved(TConstArrayView<FSampleSpec> Samples, double AnchorTime, float Position = 0.0f, float PlayRate = 1.0f,
		EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop, bool bLegacyCycleLength = false)
	{
		FAnimSequenceTrackBlendSpaceData Data;
		Data.Position = Position;
		Data.PlayRate = PlayRate;
		Data.LoopMode = LoopMode;

		FAnimSequenceTrackPackedData Request = FAnimSequenceTrackPackedData::Pack(Data, AnchorTime);
		Request.SetNumSamples(Samples.Num());
		Request.SetLegacyCycleLength(bLegacyCycleLength);
		for (int32 SampleIndex = 0; SampleIndex < Samples.Num(); ++SampleIndex)
		{
			Request.SetSampleData(SampleIndex, Samples[SampleIndex].SequenceIndex, FFloat16(Samples[SampleIndex].Weight));
		}
		Request.ResetPatchFlags();
		return Request;
	}

	// Simulates SetBlendSpacePosition followed by the resolve in SubmitChanges.
	static FAnimSequenceTrackPackedData ResolveNewWeights(const FAnimSequenceTrackPackedData& Displayed, TConstArrayView<FSampleSpec> Samples, double AnchorTime, bool bLegacyCycleLength = false)
	{
		FAnimSequenceTrackPackedData Resolved = Displayed;
		Resolved.SetBlendSpacePosition(FVector2f(1.0f, 0.0f));
		Resolved.SetNumSamples(Samples.Num());
		Resolved.SetLegacyCycleLength(bLegacyCycleLength);
		for (int32 SampleIndex = 0; SampleIndex < Samples.Num(); ++SampleIndex)
		{
			Resolved.SetSampleData(SampleIndex, Samples[SampleIndex].SequenceIndex, FFloat16(Samples[SampleIndex].Weight));
		}
		UE::AnimSequenceTrack::ReanchorBlendSpace(Resolved, Displayed, AnchorTime, GetSequenceLength);
		return Resolved;
	}

	static double GetSampleTime(const FAnimSequenceTrackPackedData& Request, uint32 SampleIndex, double WorldTime)
	{
		const float CycleLength = UE::AnimSequenceTrack::GetBlendSpaceCycleLength(Request, GetSequenceLength);
		const float SampleLength = GetSequenceLength(Request.GetSampleSequenceIndex(SampleIndex));
		return UE::AnimSequenceTrack::GetBlendSpaceSampleTime(Request, Request.GetTimePosition(WorldTime), CycleLength, SampleLength);
	}

	// Reference for UBlendSpace::GetAnimationLengthFromSampleData, with fp16 weights.
	static double GetReferenceCycleLength(TConstArrayView<FSampleSpec> Samples, bool bLegacyCycleLength)
	{
		double Speed = 0.0;
		double WeightedLength = 0.0;
		double Weight = 0.0;
		for (const FSampleSpec& Sample : Samples)
		{
			const double SampleWeight = FFloat16(Sample.Weight).GetFloat();
			const double Length = SequenceLengths[Sample.SequenceIndex];
			Speed += Length != 0.0 ? SampleWeight / Length : 0.0;
			WeightedLength += SampleWeight * Length;
			Weight += SampleWeight;
		}

		if (bLegacyCycleLength)
		{
			return Weight > 0.0 ? WeightedLength / Weight : 0.0;
		}
		return (Speed > 0.0 && Weight > 0.0) ? Weight / Speed : 0.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTrackBlendSpaceCycleTimeTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.BlendSpaceCycleTime",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackBlendSpaceCycleTimeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider::Tests::BlendSpaceCycle;
	using namespace UE::AnimSequenceTrack;

	constexpr double StartTime = 10.0;
	constexpr double TimeTolerance = 1.0e-6;
	const FSampleSpec Walk{ 0, 1.0f };

	{
		const TArray<TArray<FSampleSpec>> Cases =
		{
			{ Walk },
			{ { 0, 0.5f }, { 1, 0.5f } },
			{ { 0, 0.3f }, { 1, 0.3f }, { 3, 0.4f } },
			{ { 0, 0.123f }, { 1, 0.877f } },
			{ { 0, 1.0f }, { 1, 0.0f } },
			{ { 0, 0.5f }, { 2, 0.5f } },
		};

		for (const bool bLegacy : { false, true })
		{
			for (int32 CaseIndex = 0; CaseIndex < Cases.Num(); ++CaseIndex)
			{
				const FAnimSequenceTrackPackedData Request = MakeResolved(Cases[CaseIndex], StartTime, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Loop, bLegacy);
				const float CycleLength = GetBlendSpaceCycleLength(Request, GetSequenceLength);
				const float Expected = static_cast<float>(GetReferenceCycleLength(Cases[CaseIndex], bLegacy));
				TestEqual(FString::Printf(TEXT("Cycle length case %d%s"), CaseIndex, bLegacy ? TEXT(" (legacy)") : TEXT("")), CycleLength, Expected);
			}
		}

		const auto GetLegacyCycleLength = [&](TConstArrayView<FSampleSpec> Samples)
		{
			return GetBlendSpaceCycleLength(MakeResolved(Samples, StartTime, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Loop, true), GetSequenceLength);
		};
		TestEqual(TEXT("Walk/run 50/50 cycle length (legacy, arithmetic)"), GetLegacyCycleLength(Cases[1]), 3.25f, 1.0e-6f);
		TestEqual(TEXT("A zero-length sample keeps its weight (legacy)"), GetLegacyCycleLength(Cases[5]), 2.0f);
		TestEqual(TEXT("Only zero-length samples: no cycle length (legacy)"), GetLegacyCycleLength({ { 2, 1.0f } }), 0.0f);

		TestEqual(TEXT("Walk/run 50/50 cycle length (harmonic)"), GetBlendSpaceCycleLength(MakeResolved(Cases[1], StartTime), GetSequenceLength), 1.0f / (0.5f / 4.0f + 0.5f / 2.5f), 1.0e-6f);
		TestEqual(TEXT("A zero-length sample keeps its weight, as in UE"), GetBlendSpaceCycleLength(MakeResolved(Cases[5], StartTime), GetSequenceLength), 8.0f);
		TestEqual(TEXT("Only zero-length samples: no cycle length"), GetBlendSpaceCycleLength(MakeResolved({ { 2, 1.0f } }, StartTime), GetSequenceLength), 0.0f);
		TestEqual(TEXT("No samples: no cycle length"), GetBlendSpaceCycleLength(MakeResolved({}, StartTime), GetSequenceLength), 0.0f);
		TestEqual(TEXT("Zero weights: no cycle length"), GetBlendSpaceCycleLength(MakeResolved({ { 0, 0.0f }, { 1, 0.0f } }, StartTime), GetSequenceLength), 0.0f);

		const FAnimSequenceTrackPackedData ZeroLength = MakeResolved({ { 2, 1.0f } }, StartTime, 0.25f);
		TestEqual(TEXT("Zero cycle length falls back to raw time"), GetSampleTime(ZeroLength, 0, StartTime + 1.0), 1.25, TimeTolerance);
	}

	// Unequal lengths stay in sync: looping, clamped, and reversed.
	{
		const TArray<FSampleSpec> Samples = { { 0, 0.4f }, { 1, 0.6f } };
		const struct
		{
			const TCHAR* Name;
			float PlayRate;
			EAnimSequenceTrackLoopMode LoopMode;
		} Cases[] =
		{
			{ TEXT("Loop"), 1.0f, EAnimSequenceTrackLoopMode::Loop },
			{ TEXT("Loop reversed"), -1.5f, EAnimSequenceTrackLoopMode::Loop },
			{ TEXT("Clamp"), 1.0f, EAnimSequenceTrackLoopMode::Clamp },
			{ TEXT("Clamp reversed"), -1.5f, EAnimSequenceTrackLoopMode::Clamp },
		};

		for (const auto& Case : Cases)
		{
			const FAnimSequenceTrackPackedData Request = MakeResolved(Samples, StartTime, 0.5f, Case.PlayRate, Case.LoopMode);
			bool bInPhase = true;
			bool bInRange = true;
			for (int32 Step = 0; Step < 400; ++Step)
			{
				const double WorldTime = StartTime + Step * 0.037;
				const double WalkPhase = GetSampleTime(Request, 0, WorldTime) / SequenceLengths[0];
				const double RunPhase = GetSampleTime(Request, 1, WorldTime) / SequenceLengths[1];
				bInPhase &= FMath::IsNearlyEqual(WalkPhase, RunPhase, 1.0e-9);
				bInRange &= Case.LoopMode == EAnimSequenceTrackLoopMode::Loop ? (WalkPhase >= 0.0 && WalkPhase < 1.0) : (WalkPhase >= 0.0 && WalkPhase <= 1.0);
			}
			TestTrue(FString::Printf(TEXT("%s: samples stay in phase"), Case.Name), bInPhase);
			TestTrue(FString::Printf(TEXT("%s: phase stays in range"), Case.Name), bInRange);
		}

		const FAnimSequenceTrackPackedData Clamped = MakeResolved(Samples, StartTime, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Clamp);
		TestEqual(TEXT("Clamp: walk ends at its length"), GetSampleTime(Clamped, 0, StartTime + 100.0), 4.0, TimeTolerance);
		TestEqual(TEXT("Clamp: run ends at its length"), GetSampleTime(Clamped, 1, StartTime + 100.0), 2.5, TimeTolerance);

		const FAnimSequenceTrackPackedData Looping = MakeResolved(Samples, StartTime);
		const double CycleLength = GetBlendSpaceCycleLength(Looping, GetSequenceLength);
		TestEqual(TEXT("Loop: a quarter cycle"), GetSampleTime(Looping, 1, StartTime + 0.25 * CycleLength), 0.25 * 2.5, TimeTolerance);
	}

	// With equal lengths, sample times match the raw request time.
	{
		const TArray<FSampleSpec> Samples = { { 3, 0.3f }, { 4, 0.7f } };
		for (const EAnimSequenceTrackLoopMode LoopMode : { EAnimSequenceTrackLoopMode::Loop, EAnimSequenceTrackLoopMode::Clamp })
		{
			const FAnimSequenceTrackPackedData Request = MakeResolved(Samples, StartTime, 0.2f, 1.3f, LoopMode);
			bool bMatchesRawTime = true;
			for (int32 Step = 0; Step < 200; ++Step)
			{
				const double WorldTime = StartTime + Step * 0.029;
				const float RawPosition = FAnimSequenceTrackPackedData::WrapPosition(LoopMode, Request.GetTimePosition(WorldTime), 1.0);
				const float SamplePosition = FAnimSequenceTrackPackedData::WrapPosition(LoopMode, GetSampleTime(Request, 1, WorldTime), 1.0);
				bMatchesRawTime &= FMath::IsNearlyEqual(RawPosition, SamplePosition, 1.0e-5f) || FMath::IsNearlyEqual(FMath::Abs(RawPosition - SamplePosition), 1.0f, 1.0e-5f);
			}
			TestTrue(FString::Printf(TEXT("Equal lengths (%s) match the raw time"), LoopMode == EAnimSequenceTrackLoopMode::Loop ? TEXT("Loop") : TEXT("Clamp")), bMatchesRawTime);
		}
	}

	// A weight change keeps each sample's time at the anchor, then plays at the new cycle length.
	{
		const TArray<FSampleSpec> WalkHeavy = { { 0, 0.9f }, { 1, 0.1f } };
		const TArray<FSampleSpec> RunHeavy = { { 0, 0.1f }, { 1, 0.9f } };

		for (const EAnimSequenceTrackLoopMode LoopMode : { EAnimSequenceTrackLoopMode::Loop, EAnimSequenceTrackLoopMode::Clamp })
		{
			for (const float PlayRate : { 1.0f, -0.75f, 0.0f })
			{
				const FString Name = FString::Printf(TEXT("Reanchor (%s, rate %.2f)"), LoopMode == EAnimSequenceTrackLoopMode::Loop ? TEXT("Loop") : TEXT("Clamp"), PlayRate);
				const FAnimSequenceTrackPackedData Displayed = MakeResolved(WalkHeavy, StartTime, 1.3f, PlayRate, LoopMode);
				const double AnchorTime = StartTime + 2.7;
				const FAnimSequenceTrackPackedData Resolved = ResolveNewWeights(Displayed, RunHeavy, AnchorTime);

				for (uint32 SampleIndex = 0; SampleIndex < 2; ++SampleIndex)
				{
					TestEqual(FString::Printf(TEXT("%s: sample %u continues at the anchor"), *Name, SampleIndex),
						GetSampleTime(Resolved, SampleIndex, AnchorTime), GetSampleTime(Displayed, SampleIndex, AnchorTime), TimeTolerance);
				}

				const double DeltaTime = 0.05;
				const double NewCycleLength = GetBlendSpaceCycleLength(Resolved, GetSequenceLength);
				const double ExpectedPhase = GetBlendSpacePhase(LoopMode, GetSampleTime(Displayed, 1, AnchorTime) / SequenceLengths[1] * NewCycleLength + DeltaTime * PlayRate, NewCycleLength);
				TestEqual(FString::Printf(TEXT("%s: advances at the new cycle length"), *Name),
					GetSampleTime(Resolved, 1, AnchorTime + DeltaTime) / SequenceLengths[1], ExpectedPhase, TimeTolerance);
			}
		}

		const FAnimSequenceTrackPackedData LongDisplayed = MakeResolved(WalkHeavy, StartTime, 72000.0f);
		const double LongAnchor = StartTime + 1.0 / 60.0;
		const FAnimSequenceTrackPackedData LongResolved = ResolveNewWeights(LongDisplayed, RunHeavy, LongAnchor);
		TestEqual(TEXT("Reanchor after twenty hours continues at the anchor"), GetSampleTime(LongResolved, 0, LongAnchor), GetSampleTime(LongDisplayed, 0, LongAnchor), TimeTolerance);

		FAnimSequenceTrackBlendSpaceData ReplaceData;
		ReplaceData.Position = 0.5f;
		FAnimSequenceTrackPackedData Replaced = FAnimSequenceTrackPackedData::Pack(ReplaceData, LongAnchor);
		Replaced.SetNumSamples(2);
		Replaced.SetSampleData(0, 0, FFloat16(0.1f));
		Replaced.SetSampleData(1, 1, FFloat16(0.9f));
		ReanchorBlendSpace(Replaced, LongDisplayed, LongAnchor, GetSequenceLength);
		TestEqual(TEXT("Replace keeps its given cycle time"), Replaced.GetTimePosition(LongAnchor), 0.5, TimeTolerance);

		// An asset edit switching to the legacy length re-anchors like a weight change.
		const FAnimSequenceTrackPackedData CurrentLength = MakeResolved(WalkHeavy, StartTime, 1.3f);
		const double EditAnchor = StartTime + 2.7;
		const FAnimSequenceTrackPackedData LegacyLength = ResolveNewWeights(CurrentLength, WalkHeavy, EditAnchor, true);
		TestNotEqual(TEXT("Legacy flag changes the cycle length"), GetBlendSpaceCycleLength(LegacyLength, GetSequenceLength), GetBlendSpaceCycleLength(CurrentLength, GetSequenceLength));
		TestEqual(TEXT("Legacy flag change continues at the anchor"), GetSampleTime(LegacyLength, 0, EditAnchor), GetSampleTime(CurrentLength, 0, EditAnchor), TimeTolerance);

		// After a load, the previous samples are unknown.
		const FAnimSequenceTrackPackedData Unresolved = MakeResolved({}, StartTime, 0.5f);
		const FAnimSequenceTrackPackedData FromUnresolved = ResolveNewWeights(Unresolved, RunHeavy, StartTime + 1.0);
		TestEqual(TEXT("No previous samples keeps the cycle time"), FromUnresolved.GetTimePosition(StartTime + 1.0), 1.5, TimeTolerance);
	}

	{
		FAnimSequenceTrackPackedData Request = MakeResolved({ { 0, 0.4f }, { 1, 0.6f } }, StartTime, 0.3f);
		const double AnchorTime = StartTime + 1.9;
		const double WalkBefore = GetSampleTime(Request, 0, AnchorTime);
		Request.SetPlayRate(1.7f, AnchorTime);
		TestEqual(TEXT("Play rate change continues at the anchor"), GetSampleTime(Request, 0, AnchorTime), WalkBefore, TimeTolerance);
	}

	{
		const TArray<FSampleSpec> Samples = { { 0, 0.4f }, { 1, 0.6f } };
		const double AnchorTime = StartTime + 50.0;

		FAnimSequenceTrackPackedData Clamped = MakeResolved(Samples, StartTime, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Clamp);
		Clamped.SetLoopMode(EAnimSequenceTrackLoopMode::Loop, AnchorTime, GetBlendSpaceCycleLength(Clamped, GetSequenceLength));
		TestTrue(TEXT("Clamp to loop past the end stays on the last phase"), GetSampleTime(Clamped, 0, AnchorTime) / SequenceLengths[0] > 1.0 - 1.0e-4);
		TestTrue(TEXT("Clamp to loop past the end then wraps"), GetSampleTime(Clamped, 0, AnchorTime + 0.1) < 0.2);

		FAnimSequenceTrackPackedData Looping = MakeResolved(Samples, StartTime, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Loop);
		const double RunBefore = GetSampleTime(Looping, 1, AnchorTime);
		Looping.SetLoopMode(EAnimSequenceTrackLoopMode::Clamp, AnchorTime, GetBlendSpaceCycleLength(Looping, GetSequenceLength));
		TestEqual(TEXT("Loop to clamp keeps the phase"), GetSampleTime(Looping, 1, AnchorTime), RunBefore, 1.0e-5);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
