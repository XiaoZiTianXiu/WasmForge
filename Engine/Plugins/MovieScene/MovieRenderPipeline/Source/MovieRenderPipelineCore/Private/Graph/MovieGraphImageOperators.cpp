// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphImageOperators.h"

#include "Algo/Partition.h"
#include "Async/ParallelFor.h"
#include "Graph/MovieGraphDataTypes.h"
#include "ImageCore.h"
#include "ImagePixelData.h"
#include "Math/Float16Color.h"
#include "Math/NumericLimits.h"
#include "MovieRenderPipelineCoreModule.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Templates/TypeCompatibleBytes.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphImageOperators)

namespace UE::MovieGraph::ImageOperators::Private
{
	/** Pixels per parallel batch. */
	static constexpr int64 BatchSize = 64 * 1024;

	/** Remap's percentile search buckets values by the top bits of their ordered keys (see GetOrderedKey). */
	static constexpr int32 KeyBucketBits = 12;
	static constexpr int32 NumKeyBuckets = 1 << KeyBucketBits;

	static FLinearColor ToLinear(const FLinearColor& InPixel)
	{
		return InPixel;
	}

	static FLinearColor ToLinear(const FFloat16Color& InPixel)
	{
		return InPixel.GetFloats();
	}

	static float GetChannel(const FLinearColor& InColor, const EMovieGraphImageChannel InChannel)
	{
		switch (InChannel)
		{
		case EMovieGraphImageChannel::Green:
			return InColor.G;
		case EMovieGraphImageChannel::Blue:
			return InColor.B;
		case EMovieGraphImageChannel::Alpha:
			return InColor.A;
		default:
			return InColor.R;
		}
	}

	static int32 GetNumBatches(const int64 InNumPixels)
	{
		return static_cast<int32>(FMath::DivideAndRoundUp(InNumPixels, BatchSize));
	}

	/** Calls InVisit(BatchIndex, First, End) for each batch of InNumPixels pixels, in parallel. */
	template<typename TVisit>
	static void ForEachBatch(const int64 InNumPixels, const TVisit& InVisit)
	{
		ParallelFor(GetNumBatches(InNumPixels), [InNumPixels, &InVisit](int32 BatchIndex)
		{
			const int64 First = BatchIndex * BatchSize;
			InVisit(BatchIndex, First, FMath::Min(First + BatchSize, InNumPixels));
		});
	}

	/** Replaces every pixel with InTransform(pixel), in parallel. InTransform takes and returns an FLinearColor. */
	template<typename TPixelType, typename TTransform>
	static void TransformPixels(TArrayView64<TPixelType> InOutPixels, const TTransform& InTransform)
	{
		TPixelType* Pixels = InOutPixels.GetData();
		ForEachBatch(InOutPixels.Num(), [Pixels, &InTransform](int32 BatchIndex, int64 First, int64 End)
		{
			for (int64 Index = First; Index < End; ++Index)
			{
				Pixels[Index] = TPixelType(InTransform(ToLinear(Pixels[Index])));
			}
		});
	}

	/** Outputs call operations for every frame, so the warning is logged once per process. */
	static void WarnAboutEightBitPixels()
	{
		static std::atomic<bool> bWarned{ false };
		if (!bWarned.exchange(true))
		{
			UE_LOGF(LogMovieRenderPipelineIO, Warning, "Image operators need more than 8 bits per channel, so 8-bit pixels are written unchanged.");
		}
	}

	/** Calls InOperate with the image's pixels as a view of FFloat16Color or of FLinearColor. 8-bit pixels are left unchanged. */
	template<typename TOperate>
	static void OperateOnFloatPixels(FImagePixelData* InOutPixelData, const TOperate& InOperate)
	{
		if (!InOutPixelData)
		{
			return;
		}

		FImageView View = InOutPixelData->GetImageView();
		switch (InOutPixelData->GetType())
		{
		case EImagePixelType::Float16:
			InOperate(View.AsRGBA16F());
			break;
		case EImagePixelType::Float32:
			InOperate(View.AsRGBA32F());
			break;
		default:
			WarnAboutEightBitPixels();
			break;
		}
	}

	static float ReciprocalAboveZero(const float InValue)
	{
		return InValue > 0.f ? 1.0f / InValue : InValue;
	}

	/** A key that orders like the float it is made from: positive floats get the sign bit set, negative ones have every bit flipped. */
	static uint32 GetOrderedKey(const float InValue)
	{
		const uint32 Bits = BitCast<uint32>(InValue);
		return (Bits & 0x80000000u) ? ~Bits : (Bits | 0x80000000u);
	}

	static int32 GetKeyBucket(const float InValue)
	{
		return static_cast<int32>(GetOrderedKey(InValue) >> (32 - KeyBucketBits));
	}

	/** Finds the bucket that holds the value at InRank of all the values InBucketCounts counts, and the value's rank within its bucket. */
	static void FindBucket(TConstArrayView<int64> InBucketCounts, const int64 InRank, int32& OutBucket, int64& OutRankInBucket)
	{
		int64 Before = 0;
		for (int32 Bucket = 0; Bucket < InBucketCounts.Num(); ++Bucket)
		{
			if (InRank < Before + InBucketCounts[Bucket])
			{
				OutBucket = Bucket;
				OutRankInBucket = InRank - Before;
				return;
			}
			Before += InBucketCounts[Bucket];
		}
		checkNoEntry();
	}

	/** A range that values are mapped to 0-1 from. */
	struct FUnitRange
	{
		float Low = 0.f;
		float High = 1.f;
		float InvRange = 1.f;

		/** Whether Low is mapped to 1 and High to 0. */
		bool bInvert = false;

		/** Whether High - Low overflows a float, so that values are mapped in double. */
		bool bInDouble = false;

		float Map(const float InValue) const
		{
			const float Clamped = FMath::Clamp(InValue, Low, High);
			if (bInDouble)
			{
				const double Offset = bInvert ? static_cast<double>(High) - Clamped : static_cast<double>(Clamped) - Low;
				return static_cast<float>(Offset / (static_cast<double>(High) - Low));
			}
			return (bInvert ? High - Clamped : Clamped - Low) * InvRange;
		}
	};

	struct FChannelToGray
	{
		explicit FChannelToGray(const UMovieGraphImageOperator_ChannelToGray& InOperator)
			: Channel(InOperator.Channel)
		{
		}

		EMovieGraphImageChannel Channel;

		template<typename TPixelType>
		void operator()(TArrayView64<TPixelType> InOutPixels) const
		{
			const EMovieGraphImageChannel CopiedChannel = Channel;
			TransformPixels(InOutPixels, [CopiedChannel](const FLinearColor& InColor)
			{
				const float Value = GetChannel(InColor, CopiedChannel);
				return FLinearColor(Value, Value, Value, InColor.A);
			});
		}
	};

	struct FReciprocal
	{
		template<typename TPixelType>
		void operator()(TArrayView64<TPixelType> InOutPixels) const
		{
			TransformPixels(InOutPixels, [](const FLinearColor& InColor)
			{
				return FLinearColor(ReciprocalAboveZero(InColor.R), ReciprocalAboveZero(InColor.G), ReciprocalAboveZero(InColor.B), InColor.A);
			});
		}
	};

	struct FRemap
	{
		explicit FRemap(const UMovieGraphImageOperator_Remap& InOperator)
			: Range(InOperator.Range)
			, RangeMin(InOperator.RangeMin)
			, RangeMax(InOperator.RangeMax)
			, LowPercentile(InOperator.LowPercentile)
			, HighPercentile(InOperator.HighPercentile)
			, RangeChannel(InOperator.RangeChannel)
			, CountedValues(InOperator.CountedValues)
		{
		}

		EMovieGraphRemapRange Range;
		float RangeMin;
		float RangeMax;
		float LowPercentile;
		float HighPercentile;
		EMovieGraphImageChannel RangeChannel;
		EMovieGraphRemapCountedValues CountedValues;

		bool IsCounted(const float InValue) const
		{
			return FMath::IsFinite(InValue) && (CountedValues != EMovieGraphRemapCountedValues::AboveZero || InValue > 0.f);
		}

		/** Calls InVisit(Value) for each counted Range Channel value of the pixels from InFirst to InEnd. */
		template<typename TPixelType, typename TVisit>
		void ForEachCounted(const TPixelType* InPixels, const int64 InFirst, const int64 InEnd, const TVisit& InVisit) const
		{
			for (int64 Index = InFirst; Index < InEnd; ++Index)
			{
				const float Value = GetChannel(ToLinear(InPixels[Index]), RangeChannel);
				if (IsCounted(Value))
				{
					InVisit(Value);
				}
			}
		}

		/** Returns the counted Range Channel values of InPixels that InKeep(Value) is true for, in pixel order. */
		template<typename TPixelType, typename TKeep>
		TArray64<float> GatherCounted(TArrayView64<TPixelType> InPixels, const TKeep& InKeep) const
		{
			const TPixelType* Pixels = InPixels.GetData();
			const FRemap Settings = *this;

			// Each batch counts its values, so that a second pass can copy them in parallel, each batch to its own place.
			TArray<int64> BatchStarts;
			BatchStarts.SetNumZeroed(GetNumBatches(InPixels.Num()) + 1);
			int64* Starts = BatchStarts.GetData();
			ForEachBatch(InPixels.Num(), [Pixels, Starts, Settings, &InKeep](int32 BatchIndex, int64 First, int64 End)
			{
				int64 Count = 0;
				Settings.ForEachCounted(Pixels, First, End, [&Count, &InKeep](const float InValue)
				{
					if (InKeep(InValue))
					{
						++Count;
					}
				});
				Starts[BatchIndex + 1] = Count;
			});
			for (int32 BatchIndex = 1; BatchIndex < BatchStarts.Num(); ++BatchIndex)
			{
				Starts[BatchIndex] += Starts[BatchIndex - 1];
			}

			TArray64<float> Kept;
			Kept.SetNumUninitialized(BatchStarts.Last());
			float* KeptData = Kept.GetData();
			ForEachBatch(InPixels.Num(), [Pixels, Starts, KeptData, Settings, &InKeep](int32 BatchIndex, int64 First, int64 End)
			{
				float* Next = KeptData + Starts[BatchIndex];
				Settings.ForEachCounted(Pixels, First, End, [&Next, &InKeep](const float InValue)
				{
					if (InKeep(InValue))
					{
						*Next++ = InValue;
					}
				});
			});
			return Kept;
		}

		/**
		 * Finds the range's bounds in InPixels, lowest first, and returns whether at least two values are counted. Percentiles are the
		 * values that sorting every counted value would put at their ranks: a histogram of the values' keys, made in parallel, finds the
		 * bucket each percentile is in, so that only those buckets' values are gathered and selected among.
		 */
		template<typename TPixelType>
		bool FindRange(TArrayView64<TPixelType> InPixels, float& OutLow, float& OutHigh) const
		{
			struct FTaskRange
			{
				int64 Count = 0;
				float Min = TNumericLimits<float>::Max();
				float Max = TNumericLimits<float>::Lowest();
				TArray<int64> BucketCounts;
			};

			const TPixelType* Pixels = InPixels.GetData();
			const int64 NumPixels = InPixels.Num();
			const FRemap Settings = *this;
			const bool bMinMax = Range == EMovieGraphRemapRange::MinMax;
			TArray<FTaskRange> TaskRanges;
			ParallelForWithTaskContext(TaskRanges, GetNumBatches(NumPixels), [Pixels, NumPixels, Settings, bMinMax](FTaskRange& TaskRange, int32 BatchIndex)
			{
				if (!bMinMax && TaskRange.BucketCounts.IsEmpty())
				{
					TaskRange.BucketCounts.SetNumZeroed(NumKeyBuckets);
				}
				const int64 First = BatchIndex * BatchSize;
				Settings.ForEachCounted(Pixels, First, FMath::Min(First + BatchSize, NumPixels), [&TaskRange, bMinMax](const float InValue)
				{
					++TaskRange.Count;
					if (bMinMax)
					{
						TaskRange.Min = FMath::Min(TaskRange.Min, InValue);
						TaskRange.Max = FMath::Max(TaskRange.Max, InValue);
					}
					else
					{
						++TaskRange.BucketCounts[GetKeyBucket(InValue)];
					}
				});
			});

			FTaskRange Total;
			Total.BucketCounts.SetNumZeroed(bMinMax ? 0 : NumKeyBuckets);
			for (const FTaskRange& TaskRange : TaskRanges)
			{
				Total.Count += TaskRange.Count;
				Total.Min = FMath::Min(Total.Min, TaskRange.Min);
				Total.Max = FMath::Max(Total.Max, TaskRange.Max);
				for (int32 Bucket = 0; Bucket < TaskRange.BucketCounts.Num(); ++Bucket)
				{
					Total.BucketCounts[Bucket] += TaskRange.BucketCounts[Bucket];
				}
			}
			if (Total.Count < 2)
			{
				return false;
			}
			if (bMinMax)
			{
				OutLow = Total.Min;
				OutHigh = Total.Max;
				return true;
			}

			const int64 Count = Total.Count;
			const int64 LowIndex = FMath::Clamp<int64>(FMath::FloorToInt64(FMath::Min(LowPercentile, HighPercentile) / 100.f * Count), 0, Count - 1);
			const int64 HighIndex = FMath::Clamp<int64>(FMath::CeilToInt64(FMath::Max(LowPercentile, HighPercentile) / 100.f * Count) - 1, LowIndex, Count - 1);
			int32 LowBucket = 0;
			int32 HighBucket = 0;
			int64 LowRank = 0;
			int64 HighRank = 0;
			FindBucket(Total.BucketCounts, LowIndex, LowBucket, LowRank);
			FindBucket(Total.BucketCounts, HighIndex, HighBucket, HighRank);

			TArray64<float> Selected = GatherCounted(InPixels, [LowBucket, HighBucket](const float InValue)
			{
				const int32 Bucket = GetKeyBucket(InValue);
				return Bucket == LowBucket || Bucket == HighBucket;
			});
			float* First = Selected.GetData();
			float* Last = First + Selected.Num();
			float* HighFirst = First;
			if (LowBucket != HighBucket)
			{
				HighFirst += Algo::Partition(First, Selected.Num(), [LowBucket](const float InValue)
				{
					return GetKeyBucket(InValue) == LowBucket;
				});
			}

			// Algo has no selection algorithm.
			std::nth_element(First, First + LowRank, LowBucket == HighBucket ? Last : HighFirst);
			OutLow = First[LowRank];
			std::nth_element(HighFirst, HighFirst + HighRank, Last);
			OutHigh = HighFirst[HighRank];
			return true;
		}

		template<typename TPixelType>
		void operator()(TArrayView64<TPixelType> InOutPixels) const
		{
			FUnitRange UnitRange;
			bool bHasRange = false;
			if (Range == EMovieGraphRemapRange::Fixed)
			{
				bHasRange = FMath::IsFinite(RangeMin) && FMath::IsFinite(RangeMax);
				UnitRange.Low = FMath::Min(RangeMin, RangeMax);
				UnitRange.High = FMath::Max(RangeMin, RangeMax);
				UnitRange.bInvert = RangeMax < RangeMin;
			}
			else
			{
				bHasRange = FindRange(InOutPixels, UnitRange.Low, UnitRange.High);
				UnitRange.bInvert = Range == EMovieGraphRemapRange::Percentiles && HighPercentile < LowPercentile;
			}

			if (!bHasRange)
			{
				TransformPixels(InOutPixels, [](const FLinearColor& InColor)
				{
					return FLinearColor(0.f, 0.f, 0.f, InColor.A);
				});
				return;
			}

			// A range with no width, such as equal percentiles, would map every value to NaN.
			UnitRange.High = FMath::Max(UnitRange.High, UnitRange.Low + UE_SMALL_NUMBER);
			if (UnitRange.High <= UnitRange.Low)
			{
				// Above about 0.2 the epsilon is below Low's precision, so step to the next float instead (down from the largest float).
				UnitRange.High = std::nextafter(UnitRange.Low, TNumericLimits<float>::Max());
				if (UnitRange.High <= UnitRange.Low)
				{
					UnitRange.Low = std::nextafter(UnitRange.High, TNumericLimits<float>::Lowest());
				}
			}
			const float Width = UnitRange.High - UnitRange.Low;
			UnitRange.bInDouble = !FMath::IsFinite(Width);
			UnitRange.InvRange = 1.0f / Width;

			const FRemap Settings = *this;
			TransformPixels(InOutPixels, [Settings, UnitRange](const FLinearColor& InColor)
			{
				if (!Settings.IsCounted(GetChannel(InColor, Settings.RangeChannel)))
				{
					return FLinearColor(0.f, 0.f, 0.f, InColor.A);
				}
				return FLinearColor(UnitRange.Map(InColor.R), UnitRange.Map(InColor.G), UnitRange.Map(InColor.B), InColor.A);
			});
		}
	};
}

FMovieGraphImageOperation UMovieGraphImageOperator_ChannelToGray::MakeOperation() const
{
	return [Operation = UE::MovieGraph::ImageOperators::Private::FChannelToGray(*this)](FImagePixelData* InOutPixelData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(MoviePipeline_ImageOperator_ChannelToGray);
		UE::MovieGraph::ImageOperators::Private::OperateOnFloatPixels(InOutPixelData, Operation);
	};
}

FMovieGraphImageOperation UMovieGraphImageOperator_Reciprocal::MakeOperation() const
{
	return [](FImagePixelData* InOutPixelData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(MoviePipeline_ImageOperator_Reciprocal);
		UE::MovieGraph::ImageOperators::Private::OperateOnFloatPixels(InOutPixelData, UE::MovieGraph::ImageOperators::Private::FReciprocal());
	};
}

FMovieGraphImageOperation UMovieGraphImageOperator_Remap::MakeOperation() const
{
	return [Operation = UE::MovieGraph::ImageOperators::Private::FRemap(*this)](FImagePixelData* InOutPixelData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(MoviePipeline_ImageOperator_Remap);
		UE::MovieGraph::ImageOperators::Private::OperateOnFloatPixels(InOutPixelData, Operation);
	};
}

TArray<FMovieGraphImageOperation> UE::MovieGraph::MakeImageOperations(TConstArrayView<TObjectPtr<UMovieGraphImageOperator>> InOperators)
{
	TArray<FMovieGraphImageOperation> Operations;
	for (const TObjectPtr<UMovieGraphImageOperator>& Operator : InOperators)
	{
		if (!Operator)
		{
			continue;
		}

		FMovieGraphImageOperation Operation = Operator->MakeOperation();
		if (Operation)
		{
			Operations.Add(MoveTemp(Operation));
		}
	}
	return Operations;
}

void UE::MovieGraph::AddImageOperations(const FMovieGraphSampleState& InSampleState, const bool bInOutputStoresFloats, TArray<FPixelPreProcessor>& InOutPreProcessors)
{
	if (bInOutputStoresFloats && InSampleState.ImageOperatorOutputs != EMovieGraphImageOperatorOutputs::AllOutputs)
	{
		return;
	}

	for (const FMovieGraphImageOperation& Operation : InSampleState.ImageOperations)
	{
		InOutPreProcessors.Emplace(Operation);
	}
}
