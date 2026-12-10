// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioAnalysisMeasurements.h"

#include "Algo/Sort.h"
#include "Algo/Transform.h"
#include "AudioAnalysisTypes.h"
#include "AudioMixer.h"
#include "AudioMixerChannel.h"
#include "DSP/AlignedBuffer.h"
#include "DSP/AudioChannelUtils.h"
#include "DSP/BlockCorrelator.h"
#include "DSP/Dsp.h"
#include "DSP/EnvelopeFollower.h"
#include "DSP/FFTAlgorithm.h"
#include "DSP/LoudnessAnalyzer.h"
#include "DSP/WavFormatUtils.h"
#include "LKFSNRTFactory.h"
#include "Misc/Optional.h"
#include "OnsetNRTFactory.h"

namespace Audio::AnalysisSubsystem
{
	namespace Private
	{
		constexpr float FloorDb = FAudioAnalysisReport::FloorDb;
		constexpr float CeilingDb = -FAudioAnalysisReport::FloorDb;

		// BS.1770-4 absolute gate. WaveformAudioAnalysis::GetLUFS, which sets the stored USoundWave::LUFS, applies it to
		// the gated result too, so doing the same keeps the two in agreement.
		constexpr float AbsoluteGateLufs = -70.f;

		// EBU Tech 3342 loudness range.
		constexpr float LoudnessRangeRelativeGateLu = -20.f;
		constexpr float LoudnessRangeLowPercentile = 0.10f;
		constexpr float LoudnessRangeHighPercentile = 0.95f;

		// Frames processed between cancellation checks.
		constexpr int32 ChunkFrames = 1 << 16;

		// Longer than the true-peak interpolator's history, so its output catches up with the last input frame.
		constexpr int32 TruePeakFlushFrames = 32;

		// Below this a channel's variance is rounding error, so it counts as constant.
		constexpr double ConstantVariance = 1e-15;

		// Clamped rather than floored in linear terms, so silence reads exactly FloorDb.
		static float AmplitudeToDb(double Amplitude)
		{
			return Amplitude > 0.0 ? FMath::Clamp(Audio::ConvertToDecibels(static_cast<float>(Amplitude), 0.f), FloorDb, CeilingDb) : FloorDb;
		}

		static float PowerToDb(double Power)
		{
			return Power > 0.0 ? AmplitudeToDb(FMath::Sqrt(Power)) : FloorDb;
		}

		static float LufsOrFloor(float Lufs)
		{
			return FMath::IsFinite(Lufs) ? FMath::Max(Lufs, FloorDb) : FloorDb;
		}

		// The importers keep first-order ambisonics in AmbiX order in the quad slots.
		static TArray<FName> GetChannelNames(TConstArrayView<EAudioSpeakers> ChannelOrder, bool bIsFirstOrderAmbisonic)
		{
			if (bIsFirstOrderAmbisonic)
			{
				return { FName(TEXT("W")), FName(TEXT("Y")), FName(TEXT("Z")), FName(TEXT("X")) };
			}
			if (ChannelOrder.Num() == 1)
			{
				return { FName(TEXT("Mono")) };
			}
			TArray<FName> Names;
			Algo::Transform(WavFormatUtils::SpeakersToMixerChannels(TArray<EAudioSpeakers>(ChannelOrder)), Names, &EAudioMixerChannel::ToName);
			check(Names.Num() == ChannelOrder.Num());
			return Names;
		}

		// Weighs each channel by its own speaker rather than the mixer's channel order.
		static TArray<float> GetLoudnessWeights(TConstArrayView<EAudioSpeakers> ChannelOrder, bool bIsFirstOrderAmbisonic)
		{
			if (bIsFirstOrderAmbisonic)
			{
				return ChannelUtils::GetFirstOrderAmbisonicChannelWeights();
			}
			TArray<float> Weights = ChannelUtils::GetChannelWeights(WavFormatUtils::SpeakersToMixerChannels(TArray<EAudioSpeakers>(ChannelOrder)));
			check(Weights.Num() == ChannelOrder.Num());
			return Weights;
		}

		// K-weighted energy of the whole sound in back-to-back analysis windows, the last one zero-padded and scaled back
		// to the real number of frames, so a sound of any length gets a value.
		class FUngatedLoudness
		{
		public:
			FUngatedLoudness(float SampleRate, int32 InNumChannels, const FLKFSNRTSettings& Settings)
				: Analyzer(SampleRate, Settings.LoudnessAnalyzerSettings)
				, NumChannels(InNumChannels)
				, WindowFrames(Analyzer.GetSettings().WindowSize)
			{
				Analyzer.SetChannelWeights(Settings.ChannelWeights);
				Window.SetNumZeroed(WindowFrames * NumChannels);
				ChannelEnergies.SetNumZeroed(NumChannels);
			}

			void Add(TConstArrayView<float> Interleaved)
			{
				int32 Read = 0;
				while (Read < Interleaved.Num())
				{
					const int32 NumToCopy = FMath::Min(Interleaved.Num() - Read, Window.Num() - NumWindowSamples);
					FMemory::Memcpy(Window.GetData() + NumWindowSamples, Interleaved.GetData() + Read, NumToCopy * sizeof(float));
					NumWindowSamples += NumToCopy;
					Read += NumToCopy;
					if (NumWindowSamples == Window.Num())
					{
						AnalyzeWindow();
					}
				}
			}

			float Finish(int32 NumFrames)
			{
				if (NumWindowSamples > 0)
				{
					FMemory::Memzero(Window.GetData() + NumWindowSamples, (Window.Num() - NumWindowSamples) * sizeof(float));
					AnalyzeWindow();
				}
				if (NumFrames == 0)
				{
					return FloorDb;
				}
				const float MeanEnergy = static_cast<float>(EnergyFrames / NumFrames);
				return LufsOrFloor(FLoudnessAnalyzer::ConvertPerceptualEnergyToLKFS(MeanEnergy));
			}

		private:
			void AnalyzeWindow()
			{
				// The analyzer's energy is a mean over the window.
				EnergyFrames += static_cast<double>(Analyzer.CalculatePerceptualEnergy(Window, NumChannels, TArrayView<float>(ChannelEnergies))) * WindowFrames;
				NumWindowSamples = 0;
			}

			FMultichannelLoudnessAnalyzer Analyzer;
			int32 NumChannels = 0;
			int32 WindowFrames = 0;
			TArray<float> Window;
			TArray<float> ChannelEnergies;
			int32 NumWindowSamples = 0;
			double EnergyFrames = 0.0;
		};

		struct FChannelStats
		{
			double Sum = 0.0;
			double SumOfSquares = 0.0;
			double SumOfStepSquares = 0.0;
			float MaxAbs = 0.f;
			float TruePeak = 0.f;
			float First = 0.f;
			float Last = 0.f;
		};

		// Everything gathered in one pass over the audio, a chunk at a time. The report is filled from it afterwards.
		class FChunkMeasurements
		{
		public:
			FChunkMeasurements(float SampleRate, TConstArrayView<float> LoudnessWeights, const FAudioAnalysisSettings& Settings, const FOnsetNRTSettings* OnsetSettings)
				: NumChannels(LoudnessWeights.Num())
				, LoudnessSettings(MakeLoudnessSettings(LoudnessWeights))
				, LoudnessWorker(FAnalyzerNRTParameters(SampleRate, NumChannels), LoudnessSettings)
				, UngatedLoudness(SampleRate, NumChannels, LoudnessSettings)
				, TruePeak(NumChannels)
				, SilenceThreshold(Audio::ConvertToLinear(Settings.SilenceThresholdDb))
			{
				ChannelStats.SetNum(NumChannels);
				if (Settings.bAnalyzeOnsets)
				{
					OnsetWorker = MakeUnique<FOnsetNRTWorker>(FAnalyzerNRTParameters(SampleRate, NumChannels), *OnsetSettings);
				}
			}

			void Process(TConstArrayView<float> Chunk)
			{
				const int32 NumChunkFrames = Chunk.Num() / NumChannels;

				LoudnessWorker.Analyze(Chunk, &LoudnessResult);
				UngatedLoudness.Add(Chunk);

				TruePeakScratch.SetNumUninitialized(Chunk.Num(), EAllowShrinking::No);
				TruePeak.ProcessAudio(Chunk.GetData(), NumChunkFrames, TruePeakScratch.GetData());

				if (OnsetWorker)
				{
					OnsetWorker->Analyze(Chunk, &OnsetResult);
				}

				for (int32 Frame = 0; Frame < NumChunkFrames; ++Frame)
				{
					AccumulateFrame(Chunk.Slice(Frame * NumChannels, NumChannels), MakeArrayView(TruePeakScratch).Slice(Frame * NumChannels, NumChannels));
				}
			}

			void Finish()
			{
				LoudnessWorker.Finalize(&LoudnessResult);
				UngatedLoudnessLufs = UngatedLoudness.Finish(NumFrames);

				TArray<float> Silence;
				Silence.SetNumZeroed(TruePeakFlushFrames * NumChannels);
				TruePeakScratch.SetNumUninitialized(Silence.Num(), EAllowShrinking::No);
				TruePeak.ProcessAudio(Silence.GetData(), TruePeakFlushFrames, TruePeakScratch.GetData());
				for (int32 SampleIndex = 0; SampleIndex < TruePeakScratch.Num(); ++SampleIndex)
				{
					FChannelStats& Stats = ChannelStats[SampleIndex % NumChannels];
					Stats.TruePeak = FMath::Max(Stats.TruePeak, TruePeakScratch[SampleIndex]);
				}

				if (OnsetWorker)
				{
					OnsetWorker->Finalize(&OnsetResult);
				}
			}

			const int32 NumChannels;
			int32 NumFrames = 0;
			const FLKFSNRTSettings LoudnessSettings;
			FLKFSNRTResult LoudnessResult;
			float UngatedLoudnessLufs = FloorDb;
			TArray<FChannelStats> ChannelStats;
			double SumOfLeftRightProducts = 0.0;
			int32 FirstSoundFrame = INDEX_NONE;
			int32 LastSoundFrame = INDEX_NONE;
			FOnsetNRTResult OnsetResult;
			bool HasOnsets() const
			{
				return OnsetWorker.IsValid();
			}

		private:
			static FLKFSNRTSettings MakeLoudnessSettings(TConstArrayView<float> LoudnessWeights)
			{
				FLKFSNRTSettings Settings;
				Settings.ChannelWeights = TArray<float>(LoudnessWeights);
				return Settings;
			}

			void AccumulateFrame(TConstArrayView<float> Frame, TConstArrayView<float> FrameTruePeaks)
			{
				bool bIsSound = false;
				for (int32 Channel = 0; Channel < NumChannels; ++Channel)
				{
					const float Sample = Frame[Channel];
					const float AbsSample = FMath::Abs(Sample);
					FChannelStats& Stats = ChannelStats[Channel];
					Stats.Sum += Sample;
					Stats.SumOfSquares += static_cast<double>(Sample) * Sample;
					if (NumFrames > 0)
					{
						const double Step = static_cast<double>(Sample) - Stats.Last;
						Stats.SumOfStepSquares += Step * Step;
					}
					else
					{
						Stats.First = Sample;
					}
					Stats.Last = Sample;
					Stats.MaxAbs = FMath::Max(Stats.MaxAbs, AbsSample);
					Stats.TruePeak = FMath::Max(Stats.TruePeak, FrameTruePeaks[Channel]);
					bIsSound |= (AbsSample >= SilenceThreshold);
				}

				if (NumChannels == 2)
				{
					SumOfLeftRightProducts += static_cast<double>(Frame[0]) * Frame[1];
				}

				if (bIsSound)
				{
					if (FirstSoundFrame == INDEX_NONE)
					{
						FirstSoundFrame = NumFrames;
					}
					LastSoundFrame = NumFrames;
				}
				++NumFrames;
			}

			FLKFSNRTWorker LoudnessWorker;
			FUngatedLoudness UngatedLoudness;
			FTruePeak TruePeak;
			TArray<float> TruePeakScratch;
			TUniquePtr<FOnsetNRTWorker> OnsetWorker;
			const float SilenceThreshold;
		};

		static float GetGatedLoudness(TConstArrayView<FLKFSNRTResults> Blocks, const FLKFSNRTAggregateStats* Stats)
		{
			if (Blocks.IsEmpty() || !Stats || Stats->GatedLoudness < AbsoluteGateLufs)
			{
				return FloorDb;
			}
			return LufsOrFloor(Stats->GatedLoudness);
		}

		// Short-term values whose window covers at least ShortTermSeconds of audio. Timestamps are block centers, so the
		// blocks from the first up to one at Timestamp cover (Timestamp - FirstTimestamp) plus one block length.
		static TArray<float> GetFullShortTermLoudness(TConstArrayView<FLKFSNRTResults> Blocks, float ShortTermSeconds, float BlockSeconds)
		{
			constexpr float TimestampTolerance = 1e-3f;
			TArray<float> Values;
			if (!Blocks.IsEmpty())
			{
				const float FirstTimestamp = Blocks[0].Timestamp;
				for (const FLKFSNRTResults& Block : Blocks)
				{
					if (Block.Timestamp - FirstTimestamp + BlockSeconds >= ShortTermSeconds - TimestampTolerance)
					{
						Values.Add(Block.ShortTermLoudness);
					}
				}
			}
			return Values;
		}

		static float GetLoudnessRange(TArray<float> ShortTermLoudness)
		{
			ShortTermLoudness.RemoveAll([](float Lufs)
			{
				return !(Lufs > AbsoluteGateLufs);
			});
			if (ShortTermLoudness.Num() < 2)
			{
				return 0.f;
			}

			double MeanEnergy = 0.0;
			for (float Lufs : ShortTermLoudness)
			{
				MeanEnergy += FMath::Pow(10.0, (Lufs + 0.691) / 10.0);
			}
			MeanEnergy /= ShortTermLoudness.Num();
			const float RelativeGate = FLoudnessAnalyzer::ConvertPerceptualEnergyToLKFS(static_cast<float>(MeanEnergy)) + LoudnessRangeRelativeGateLu;

			ShortTermLoudness.RemoveAll([RelativeGate](float Lufs)
			{
				return !(Lufs > RelativeGate);
			});
			if (ShortTermLoudness.Num() < 2)
			{
				return 0.f;
			}

			Algo::Sort(ShortTermLoudness);
			const int32 LastIndex = ShortTermLoudness.Num() - 1;
			const float Low = ShortTermLoudness[FMath::RoundToInt32(LoudnessRangeLowPercentile * LastIndex)];
			const float High = ShortTermLoudness[FMath::RoundToInt32(LoudnessRangeHighPercentile * LastIndex)];
			return High - Low;
		}

		static void FillLoudness(const FChunkMeasurements& Measurements, const FAudioAnalysisSettings& Settings, FAudioAnalysisReport& OutReport)
		{
			const FLKFSNRTResult& Result = Measurements.LoudnessResult;
			const TConstArrayView<FLKFSNRTResults> Blocks = Result.GetLoudnessArray();

			OutReport.IntegratedLoudnessLufs = GetGatedLoudness(Blocks, Result.FindAggregateLoudnessStats(FLKFSNRTResult::ChannelIndexOverall));
			OutReport.UngatedLoudnessLufs = Measurements.UngatedLoudnessLufs;

			OutReport.MaxMomentaryLoudnessLufs = FloorDb;
			for (const FLKFSNRTResults& Block : Blocks)
			{
				OutReport.MaxMomentaryLoudnessLufs = FMath::Max(OutReport.MaxMomentaryLoudnessLufs, LufsOrFloor(Block.Loudness));
			}

			const TArray<float> FullShortTermLoudness = GetFullShortTermLoudness(Blocks, Measurements.LoudnessSettings.ShortTermLoudnessDuration, Measurements.LoudnessSettings.AnalysisWindowDuration);
			OutReport.MaxShortTermLoudnessLufs = FullShortTermLoudness.IsEmpty() ? OutReport.UngatedLoudnessLufs : LufsOrFloor(FMath::Max(FullShortTermLoudness));

			if (Settings.bAnalyzeLoudnessRange)
			{
				OutReport.LoudnessRangeLu = GetLoudnessRange(FullShortTermLoudness);
			}

			if (Settings.bAnalyzeLoudnessCurve && !Blocks.IsEmpty())
			{
				// Clamped in double: a long interval must not overflow int32, and past the last block it means one point.
				const double BlockSteps = FMath::RoundToDouble(static_cast<double>(Settings.LoudnessCurveIntervalSeconds) / Measurements.LoudnessSettings.AnalysisPeriod);
				const int32 BlockStep = static_cast<int32>(FMath::Clamp(BlockSteps, 1.0, static_cast<double>(Blocks.Num())));
				for (int32 BlockIndex = 0; BlockIndex < Blocks.Num(); BlockIndex += BlockStep)
				{
					const FLKFSNRTResults& Block = Blocks[BlockIndex];
					OutReport.LoudnessCurve.Add({ .TimeSeconds = Block.Timestamp, .MomentaryLufs = LufsOrFloor(Block.Loudness), .ShortTermLufs = LufsOrFloor(Block.ShortTermLoudness) });
				}
			}
		}

		static void FillChannels(const FChunkMeasurements& Measurements, TConstArrayView<FName> ChannelNames, FAudioAnalysisReport& OutReport)
		{
			const int32 NumFrames = Measurements.NumFrames;
			const int32 NumChannels = Measurements.NumChannels;
			const FLKFSNRTResult& LoudnessResult = Measurements.LoudnessResult;

			double SumOfAllSquares = 0.0;
			OutReport.SamplePeakDb = FloorDb;
			OutReport.TruePeakDb = FloorDb;
			OutReport.LoopSeamJumpDb = FloorDb;
			OutReport.Channels.Reset(NumChannels);
			for (int32 Channel = 0; Channel < NumChannels; ++Channel)
			{
				const FChannelStats& Stats = Measurements.ChannelStats[Channel];

				FAudioChannelAnalysis& ChannelAnalysis = OutReport.Channels.AddDefaulted_GetRef();
				ChannelAnalysis.ChannelName = ChannelNames[Channel];
				ChannelAnalysis.IntegratedLoudnessLufs = GetGatedLoudness(LoudnessResult.GetChannelLoudnessArray(Channel), LoudnessResult.FindAggregateLoudnessStats(Channel));
				ChannelAnalysis.SamplePeakDb = AmplitudeToDb(Stats.MaxAbs);
				ChannelAnalysis.TruePeakDb = AmplitudeToDb(Stats.TruePeak);
				ChannelAnalysis.RmsDb = NumFrames > 0 ? AmplitudeToDb(FMath::Sqrt(Stats.SumOfSquares / NumFrames)) : FloorDb;
				ChannelAnalysis.DcOffset = NumFrames > 0 ? static_cast<float>(Stats.Sum / NumFrames) : 0.f;

				OutReport.SamplePeakDb = FMath::Max(OutReport.SamplePeakDb, ChannelAnalysis.SamplePeakDb);
				OutReport.TruePeakDb = FMath::Max(OutReport.TruePeakDb, ChannelAnalysis.TruePeakDb);
				SumOfAllSquares += Stats.SumOfSquares;

				if (NumFrames > 1)
				{
					const double RmsStep = FMath::Sqrt(Stats.SumOfStepSquares / (NumFrames - 1));
					const double SeamJump = FMath::Abs(static_cast<double>(Stats.First) - Stats.Last);
					if (RmsStep > 0.0)
					{
						OutReport.LoopSeamJumpDb = FMath::Max(OutReport.LoopSeamJumpDb, AmplitudeToDb(SeamJump / RmsStep));
					}
				}
			}
			OutReport.RmsDb = NumFrames > 0 ? AmplitudeToDb(FMath::Sqrt(SumOfAllSquares / (static_cast<double>(NumFrames) * NumChannels))) : FloorDb;
		}

		static void FillSilence(const FChunkMeasurements& Measurements, float SampleRate, FAudioAnalysisReport& OutReport)
		{
			OutReport.bIsSilent = (Measurements.FirstSoundFrame == INDEX_NONE);
			OutReport.LeadingSilenceSeconds = OutReport.bIsSilent ? OutReport.DurationSeconds : Measurements.FirstSoundFrame / SampleRate;
			OutReport.TrailingSilenceSeconds = OutReport.bIsSilent ? OutReport.DurationSeconds : (Measurements.NumFrames - 1 - Measurements.LastSoundFrame) / SampleRate;
		}

		static void FillStereo(const FChunkMeasurements& Measurements, FAudioAnalysisReport& OutReport)
		{
			const int32 NumFrames = Measurements.NumFrames;
			OutReport.ChannelCorrelation = 0.f;
			OutReport.SideToMidDb = FloorDb;
			if (Measurements.NumChannels != 2 || NumFrames == 0)
			{
				return;
			}

			const FChannelStats& Left = Measurements.ChannelStats[0];
			const FChannelStats& Right = Measurements.ChannelStats[1];
			const double LeftMean = Left.Sum / NumFrames;
			const double RightMean = Right.Sum / NumFrames;
			const double LeftVariance = Left.SumOfSquares / NumFrames - LeftMean * LeftMean;
			const double RightVariance = Right.SumOfSquares / NumFrames - RightMean * RightMean;
			if (LeftVariance > ConstantVariance && RightVariance > ConstantVariance)
			{
				const double Covariance = Measurements.SumOfLeftRightProducts / NumFrames - LeftMean * RightMean;
				OutReport.ChannelCorrelation = static_cast<float>(FMath::Clamp(Covariance / FMath::Sqrt(LeftVariance * RightVariance), -1.0, 1.0));
			}

			const double MidEnergy = Left.SumOfSquares + 2.0 * Measurements.SumOfLeftRightProducts + Right.SumOfSquares;
			const double SideEnergy = Left.SumOfSquares - 2.0 * Measurements.SumOfLeftRightProducts + Right.SumOfSquares;
			if (SideEnergy > 0.0)
			{
				OutReport.SideToMidDb = MidEnergy > 0.0 ? PowerToDb(SideEnergy / MidEnergy) : CeilingDb;
			}
		}

		static void FillOnsets(const FChunkMeasurements& Measurements, FAudioAnalysisReport& OutReport)
		{
			if (!Measurements.HasOnsets() || !Measurements.OnsetResult.ContainsChannel(0))
			{
				return;
			}

			TArray<FOnset> Onsets = Measurements.OnsetResult.GetOnsetsForChannel(0);
			Algo::SortBy(Onsets, &FOnset::Timestamp);
			for (const FOnset& Onset : Onsets)
			{
				OutReport.OnsetTimesSeconds.Add(Onset.Timestamp);
				OutReport.OnsetStrengths.Add(Onset.Strength);
			}
		}

		// Differences closer together than this are one region, so a difference signal's zero crossings don't split it.
		constexpr double RegionMergeGapSeconds = 0.01;

		// Collects the stretches of frames whose difference reaches Threshold.
		class FDifferenceRegions
		{
		public:
			FDifferenceRegions(float InThreshold, int32 InMergeGapFrames)
				: Threshold(InThreshold)
				, MergeGapFrames(InMergeGapFrames)
			{
			}

			/** Frames must come in increasing order. A zero difference never counts, however low the threshold. */
			void Add(int32 Frame, float AbsDifference)
			{
				if (AbsDifference <= 0.f || AbsDifference < Threshold)
				{
					return;
				}
				if (bIsOpen && Frame - LastFrame <= MergeGapFrames)
				{
					LastFrame = Frame;
					MaxAbsDifference = FMath::Max(MaxAbsDifference, AbsDifference);
					return;
				}
				Close();
				bIsOpen = true;
				StartFrame = Frame;
				LastFrame = Frame;
				MaxAbsDifference = AbsDifference;
			}

			TArray<FAudioDifferenceRegion> Finish(float SampleRate)
			{
				Close();
				TArray<FAudioDifferenceRegion> Regions;
				Algo::Transform(FrameRegions, Regions, [SampleRate](const FFrameRegion& Region)
				{
					return FAudioDifferenceRegion{ .StartSeconds = Region.StartFrame / SampleRate, .EndSeconds = Region.EndFrame / SampleRate, .MaxDifferenceDb = AmplitudeToDb(Region.MaxAbsDifference) };
				});
				return Regions;
			}

		private:
			struct FFrameRegion
			{
				int32 StartFrame = 0;
				int32 EndFrame = 0;
				float MaxAbsDifference = 0.f;
			};

			void Close()
			{
				if (bIsOpen)
				{
					FrameRegions.Add({ .StartFrame = StartFrame, .EndFrame = LastFrame + 1, .MaxAbsDifference = MaxAbsDifference });
					bIsOpen = false;
				}
			}

			float Threshold = 0.f;
			int32 MergeGapFrames = 0;
			bool bIsOpen = false;
			int32 StartFrame = 0;
			int32 LastFrame = 0;
			float MaxAbsDifference = 0.f;
			TArray<FFrameRegion> FrameRegions;
		};

		// Sums the channels of Interleaved for each frame from FirstFrame, with silence outside the sound.
		static void SumChannels(TConstArrayView<float> Interleaved, int32 NumChannels, int32 FirstFrame, TArrayView<float> OutSums)
		{
			const int32 NumFrames = Interleaved.Num() / NumChannels;
			for (int32 Index = 0; Index < OutSums.Num(); ++Index)
			{
				const int32 Frame = FirstFrame + Index;
				float Sum = 0.f;
				if (Frame >= 0 && Frame < NumFrames)
				{
					for (int32 Channel = 0; Channel < NumChannels; ++Channel)
					{
						Sum += Interleaved[Frame * NumChannels + Channel];
					}
				}
				OutSums[Index] = Sum;
			}
		}

		// FBlockCorrelator only logs if it can't make its FFT, twice its block, and then never writes its output.
		static bool CanCorrelateBlock(int32 Log2BlockFrames)
		{
			FFFTSettings FFTSettings;
			FFTSettings.Log2Size = Log2BlockFrames + 1;
			FFTSettings.bArrays128BitAligned = true;
			FFTSettings.bEnableHardwareAcceleration = true;
			return FFFTFactory::AreFFTSettingsSupported(FFTSettings);
		}

		static double GetSumOfSquaredChannelSums(TConstArrayView<float> Interleaved, int32 NumChannels)
		{
			double Total = 0.0;
			for (int32 Start = 0; Start < Interleaved.Num(); Start += NumChannels)
			{
				float Sum = 0.f;
				for (int32 Channel = 0; Channel < NumChannels; ++Channel)
				{
					Sum += Interleaved[Start + Channel];
				}
				Total += static_cast<double>(Sum) * Sum;
			}
			return Total;
		}

		// The delay of Other relative to Reference, at most MaxLagFrames either way, that maximizes the cross-correlation of
		// their channel sums. Ties go to the delay nearest zero, and between equal and opposite delays to the positive one;
		// no correlation above FFT roundoff means none. Unset once bCanceled is set.
		static TOptional<int32> FindAlignmentOffset(
			TConstArrayView<float> Reference,
			TConstArrayView<float> Other,
			int32 NumChannels,
			int32 MaxLagFrames,
			const std::atomic<bool>& bCanceled)
		{
			// Each block correlates one hop of Reference with the stretch of Other a window of lags reaches, so the sum over
			// hops is the exact correlation for those lags, with no pairs lost at block edges. The block grows with the lag
			// range only as far as the FFT factory allows, and a wider range is searched one window at a time.
			const int32 NumLags = 2 * MaxLagFrames + 1;
			constexpr int32 MinLog2BlockFrames = 10;
			int32 Log2BlockFrames = FMath::Max(MinLog2BlockFrames, static_cast<int32>(FMath::CeilLogTwo(static_cast<uint32>(3 * MaxLagFrames))));
			while (Log2BlockFrames > MinLog2BlockFrames && !CanCorrelateBlock(Log2BlockFrames))
			{
				--Log2BlockFrames;
			}

			FBlockCorrelatorSettings CorrelatorSettings;
			CorrelatorSettings.Log2NumValuesInBlock = Log2BlockFrames;
			CorrelatorSettings.WindowType = EWindowType::None;
			CorrelatorSettings.bDoNormalize = false;
			FBlockCorrelator Correlator(CorrelatorSettings);
			const int32 BlockFrames = Correlator.GetNumInputValues();
			const int32 WindowLags = FMath::Min(NumLags, BlockFrames - BlockFrames / 3);
			const int32 HopFrames = BlockFrames - WindowLags + 1;

			FAlignedFloatBuffer ReferenceBlock;
			ReferenceBlock.SetNumZeroed(BlockFrames);
			FAlignedFloatBuffer OtherBlock;
			OtherBlock.SetNumZeroed(BlockFrames);
			FAlignedFloatBuffer Correlation;
			Correlation.SetNumZeroed(Correlator.GetNumOutputValues());
			TArray<double> SumsByLag;
			SumsByLag.SetNumZeroed(NumLags);

			const int32 NumReferenceFrames = Reference.Num() / NumChannels;
			for (int32 FirstLag = -MaxLagFrames; FirstLag <= MaxLagFrames; FirstLag += WindowLags)
			{
				const int32 NumWindowLags = FMath::Min(WindowLags, MaxLagFrames + 1 - FirstLag);
				for (int32 HopStart = 0; HopStart < NumReferenceFrames; HopStart += HopFrames)
				{
					if (bCanceled.load(std::memory_order_relaxed))
					{
						return {};
					}
					SumChannels(Reference, NumChannels, HopStart, MakeArrayView(ReferenceBlock.GetData(), HopFrames));
					SumChannels(Other, NumChannels, HopStart + FirstLag, OtherBlock);

					// The correlator computes Correlation[K] = Sum_n OtherBlock[n + K] * ReferenceBlock[n] (the opposite lag
					// sign from its header's comment), so K is a delay of FirstLag + K.
					Correlator.CrossCorrelate(OtherBlock, ReferenceBlock, Correlation);
					for (int32 Index = 0; Index < NumWindowLags; ++Index)
					{
						SumsByLag[FirstLag + MaxLagFrames + Index] += Correlation[Index];
					}
				}
			}

			// The float FFT leaves roundoff where the exact correlation is 0, as when nothing in Other is within reach of
			// Reference. A sum this small next to the largest correlation the two could reach (Cauchy-Schwarz) is that.
			constexpr double RoundoffFraction = 1e-4;
			const double MaxPossibleSum = FMath::Sqrt(GetSumOfSquaredChannelSums(Reference, NumChannels) * GetSumOfSquaredChannelSums(Other, NumChannels));

			int32 BestLag = 0;
			double BestSum = RoundoffFraction * MaxPossibleSum;
			for (int32 Distance = 0; Distance <= MaxLagFrames; ++Distance)
			{
				const int32 Lags[] = { Distance, -Distance };
				for (const int32 Lag : Lags)
				{
					const double Sum = SumsByLag[Lag + MaxLagFrames];
					if (Sum > BestSum)
					{
						BestSum = Sum;
						BestLag = Lag;
					}
				}
			}
			return BestLag;
		}
	}

	bool Analyze(
		TConstArrayView<float> Interleaved,
		const float SampleRate,
		TConstArrayView<EAudioSpeakers> ChannelOrder,
		const bool bIsFirstOrderAmbisonic,
		const FAudioAnalysisSettings& Settings,
		const FOnsetNRTSettings* OnsetSettings,
		const std::atomic<bool>& bCanceled,
		FAudioAnalysisReport& OutReport)
	{
		using namespace Private;

		const int32 NumChannels = ChannelOrder.Num();
		check(NumChannels > 0);
		check(!bIsFirstOrderAmbisonic || NumChannels == ChannelUtils::NumFirstOrderAmbisonicChannels);
		check(SampleRate > 0.f);
		check(Interleaved.Num() % NumChannels == 0);
		check(!Settings.bAnalyzeOnsets || OnsetSettings);

		const int32 NumFrames = Interleaved.Num() / NumChannels;
		OutReport.SampleRate = FMath::RoundToInt32(SampleRate);
		OutReport.NumChannels = NumChannels;
		OutReport.NumFrames = NumFrames;
		OutReport.DurationSeconds = NumFrames / SampleRate;

		FChunkMeasurements Measurements(SampleRate, GetLoudnessWeights(ChannelOrder, bIsFirstOrderAmbisonic), Settings, OnsetSettings);
		for (int32 ChunkStart = 0; ChunkStart < NumFrames; ChunkStart += ChunkFrames)
		{
			if (bCanceled.load(std::memory_order_relaxed))
			{
				return false;
			}
			const int32 NumChunkFrames = FMath::Min(ChunkFrames, NumFrames - ChunkStart);
			Measurements.Process(Interleaved.Slice(ChunkStart * NumChannels, NumChunkFrames * NumChannels));
		}
		if (bCanceled.load(std::memory_order_relaxed))
		{
			return false;
		}
		Measurements.Finish();

		FillLoudness(Measurements, Settings, OutReport);
		FillChannels(Measurements, GetChannelNames(ChannelOrder, bIsFirstOrderAmbisonic), OutReport);
		FillSilence(Measurements, SampleRate, OutReport);
		FillStereo(Measurements, OutReport);
		FillOnsets(Measurements, OutReport);
		return true;
	}

	bool AnalyzeDifference(
		TConstArrayView<float> Reference,
		TConstArrayView<float> Other,
		const float SampleRate,
		TConstArrayView<EAudioSpeakers> ChannelOrder,
		const bool bIsFirstOrderAmbisonic,
		const FAudioDifferenceSettings& Settings,
		const std::atomic<bool>& bCanceled,
		FAudioDifferenceReport& OutReport)
	{
		using namespace Private;

		const int32 NumChannels = ChannelOrder.Num();
		check(NumChannels > 0);
		check(!bIsFirstOrderAmbisonic || NumChannels == ChannelUtils::NumFirstOrderAmbisonicChannels);
		check(SampleRate > 0.f);
		check(Reference.Num() % NumChannels == 0);
		check(Other.Num() % NumChannels == 0);

		const int32 NumReferenceFrames = Reference.Num() / NumChannels;
		const int32 NumOtherFrames = Other.Num() / NumChannels;
		OutReport.SampleRate = FMath::RoundToInt32(SampleRate);
		OutReport.NumChannels = NumChannels;
		OutReport.LengthDifferenceFrames = NumOtherFrames - NumReferenceFrames;
		OutReport.AlignmentOffsetFrames = 0;
		if (Settings.bAlign)
		{
			const int32 MaxLagFrames = FMath::Max(1, FMath::RoundToInt32(Settings.MaxAlignmentSeconds * SampleRate));
			const TOptional<int32> Offset = FindAlignmentOffset(Reference, Other, NumChannels, MaxLagFrames, bCanceled);
			if (!Offset.IsSet())
			{
				return false;
			}
			OutReport.AlignmentOffsetFrames = Offset.GetValue();
		}
		const int32 Offset = OutReport.AlignmentOffsetFrames;

		// Frames are on Reference's timeline, where Other's frame F is at F - Offset.
		const int32 FirstFrame = FMath::Min(0, -Offset);
		const int32 EndFrame = FMath::Max(NumReferenceFrames, NumOtherFrames - Offset);
		OutReport.NumFramesCompared = EndFrame - FirstFrame;

		const float Threshold = Audio::ConvertToLinear(Settings.ThresholdDb);
		const int32 MergeGapFrames = FMath::RoundToInt32(RegionMergeGapSeconds * SampleRate);
		FDifferenceRegions AllRegions(Threshold, MergeGapFrames);
		TArray<FDifferenceRegions> ChannelRegions;
		ChannelRegions.Init(FDifferenceRegions(Threshold, MergeGapFrames), NumChannels);
		TArray<double> ChannelSumsOfSquares;
		ChannelSumsOfSquares.SetNumZeroed(NumChannels);
		TArray<float> ChannelMaxAbsDifferences;
		ChannelMaxAbsDifferences.SetNumZeroed(NumChannels);
		double ReferenceSumOfSquares = 0.0;

		for (int32 ChunkStart = FirstFrame; ChunkStart < EndFrame; ChunkStart += ChunkFrames)
		{
			if (bCanceled.load(std::memory_order_relaxed))
			{
				return false;
			}
			const int32 ChunkEnd = FMath::Min(EndFrame, ChunkStart + ChunkFrames);
			for (int32 Frame = ChunkStart; Frame < ChunkEnd; ++Frame)
			{
				const int32 OtherFrame = Frame + Offset;
				const bool bHasReference = Frame >= 0 && Frame < NumReferenceFrames;
				const bool bHasOther = OtherFrame >= 0 && OtherFrame < NumOtherFrames;
				float FrameMaxAbsDifference = 0.f;
				for (int32 Channel = 0; Channel < NumChannels; ++Channel)
				{
					const float ReferenceSample = bHasReference ? Reference[Frame * NumChannels + Channel] : 0.f;
					const float OtherSample = bHasOther ? Other[OtherFrame * NumChannels + Channel] : 0.f;
					const float AbsDifference = FMath::Abs(OtherSample - ReferenceSample);
					ChannelSumsOfSquares[Channel] += static_cast<double>(AbsDifference) * AbsDifference;
					ChannelMaxAbsDifferences[Channel] = FMath::Max(ChannelMaxAbsDifferences[Channel], AbsDifference);
					ChannelRegions[Channel].Add(Frame, AbsDifference);
					ReferenceSumOfSquares += static_cast<double>(ReferenceSample) * ReferenceSample;
					FrameMaxAbsDifference = FMath::Max(FrameMaxAbsDifference, AbsDifference);
				}
				AllRegions.Add(Frame, FrameMaxAbsDifference);
			}
		}

		const TArray<FName> ChannelNames = GetChannelNames(ChannelOrder, bIsFirstOrderAmbisonic);
		double SumOfAllSquares = 0.0;
		float MaxAbsDifference = 0.f;
		OutReport.Channels.Reset(NumChannels);
		for (int32 Channel = 0; Channel < NumChannels; ++Channel)
		{
			FAudioChannelDifference& ChannelDifference = OutReport.Channels.AddDefaulted_GetRef();
			ChannelDifference.ChannelName = ChannelNames[Channel];
			ChannelDifference.MaxDifferenceDb = AmplitudeToDb(ChannelMaxAbsDifferences[Channel]);
			ChannelDifference.ResidualRmsDb = OutReport.NumFramesCompared > 0 ? PowerToDb(ChannelSumsOfSquares[Channel] / OutReport.NumFramesCompared) : FloorDb;
			ChannelDifference.DifferenceRegions = ChannelRegions[Channel].Finish(SampleRate);
			SumOfAllSquares += ChannelSumsOfSquares[Channel];
			MaxAbsDifference = FMath::Max(MaxAbsDifference, ChannelMaxAbsDifferences[Channel]);
		}

		OutReport.bBitIdentical = OutReport.LengthDifferenceFrames == 0 && Offset == 0 && MaxAbsDifference == 0.f;
		OutReport.MaxDifferenceDb = AmplitudeToDb(MaxAbsDifference);
		OutReport.ResidualRmsDb = OutReport.NumFramesCompared > 0 ? PowerToDb(SumOfAllSquares / (static_cast<double>(OutReport.NumFramesCompared) * NumChannels)) : FloorDb;
		if (SumOfAllSquares > 0.0)
		{
			OutReport.ResidualRelativeDb = ReferenceSumOfSquares > 0.0 ? PowerToDb(SumOfAllSquares / ReferenceSumOfSquares) : CeilingDb;
		}
		else
		{
			OutReport.ResidualRelativeDb = FloorDb;
		}
		OutReport.DifferenceRegions = AllRegions.Finish(SampleRate);
		return true;
	}
}
