// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceTrackRootMotion.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationAsset.h"
#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"

///////////////////////////////////////////////////////////////////////////////////////////////////

FTransform FAnimSequenceRootTrack::Sample(float Time) const
{
	const int32 NumKeys = FMath::Min(Rotations.Num(), Translations.Num());
	if (NumKeys == 0)
	{
		return FTransform::Identity;
	}

	if (NumKeys == 1 || PlayLength <= 0.0f)
	{
		return FTransform(FQuat(Rotations[0]), FVector(Translations[0]));
	}

	const float KeyPosition = FMath::Clamp(Time, 0.0f, PlayLength) / PlayLength * static_cast<float>(NumKeys - 1);
	const int32 Key0 = FMath::Min(FMath::FloorToInt32(KeyPosition), NumKeys - 1);
	const int32 Key1 = FMath::Min(Key0 + 1, NumKeys - 1);
	const float Alpha = bStepInterpolation ? 0.0f : KeyPosition - static_cast<float>(Key0);

	const FQuat4f Rotation = FQuat4f::FastLerp(Rotations[Key0], Rotations[Key1], Alpha).GetNormalized();
	const FVector3f Translation = FMath::Lerp(Translations[Key0], Translations[Key1], Alpha);
	return FTransform(FQuat(Rotation), FVector(Translation));
}

FTransform FAnimSequenceRootTrack::ExtractRootMotionFromRange(float StartTime, float EndTime) const
{
	return Sample(EndTime).GetRelativeTransform(Sample(StartTime));
}

FTransform FAnimSequenceRootTrack::ExtractRootMotion(float StartPosition, float DeltaPosition, bool bLooping) const
{
	if (DeltaPosition == 0.0f || PlayLength <= 0.0f)
	{
		return FTransform::Identity;
	}

	FRootMotionMovementParams RootMotionParams;
	const bool bPlayingBackwards = DeltaPosition < 0.0f;
	float PreviousPosition = bLooping ? FMath::Wrap(StartPosition, 0.f, PlayLength) : StartPosition;
	float CurrentPosition = PreviousPosition;
	float DesiredDeltaMove = DeltaPosition;

	const int32 MaxIterations = 2 + FMath::CeilToInt32(FMath::Abs(DeltaPosition) / PlayLength);
	for (int32 Iteration = 0; Iteration < MaxIterations; ++Iteration)
	{
		const ETypeAdvanceAnim AdvanceType = FAnimationRuntime::AdvanceTime(false, DesiredDeltaMove, CurrentPosition, PlayLength);
		RootMotionParams.Accumulate(ExtractRootMotionFromRange(PreviousPosition, CurrentPosition));

		if (AdvanceType != ETAA_Finished || !bLooping)
		{
			break;
		}

		DesiredDeltaMove -= CurrentPosition - PreviousPosition;
		PreviousPosition = bPlayingBackwards ? PlayLength : 0.0f;
		CurrentPosition = PreviousPosition;
	}

	return RootMotionParams.bHasRootMotion ? RootMotionParams.GetRootMotionTransform() : FTransform::Identity;
}

TUniquePtr<FAnimSequenceRootTrack> FAnimSequenceRootTrack::Bake(const UAnimSequence& Sequence)
{
	if (!Sequence.IsBoneCompressedDataValid())
	{
		return nullptr;
	}

	FAnimExtractContext Context;
#if WITH_EDITOR
	Context.bEnforceCompressedDataSampling = true;
#endif

	int32 NumKeys = 0;
	{
		const auto CompressedData = Sequence.GetCompressedData(Context);
		if (!CompressedData.Get().CompressedDataStructure)
		{
			return nullptr;
		}
		NumKeys = CompressedData.Get().CompressedDataStructure->CompressedNumberOfKeys;
	}

	TUniquePtr<FAnimSequenceRootTrack> Track = MakeUnique<FAnimSequenceRootTrack>();
	Track->PlayLength = static_cast<float>(Sequence.GetPlayLength());
	Track->bStepInterpolation = Sequence.Interpolation == EAnimInterpolationType::Step;

	FTransform RootToComponent = FTransform::Identity;
	if (const USkeleton* Skeleton = Sequence.GetSkeleton())
	{
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		if (RefSkeleton.GetNum() > 0)
		{
			RootToComponent = RefSkeleton.GetRefBonePose()[0].Inverse();
		}
	}

	NumKeys = FMath::Max(NumKeys, 1);
	Track->Rotations.Reserve(NumKeys);
	Track->Translations.Reserve(NumKeys);

	for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
	{
		Context.CurrentTime = NumKeys > 1 ? Sequence.GetPlayLength() * KeyIndex / (NumKeys - 1) : 0.0;
		const FTransform Key = RootToComponent * Sequence.ExtractRootTrackTransform(Context, nullptr);
		Track->Rotations.Add(FQuat4f(Key.GetRotation().GetNormalized()));
		Track->Translations.Add(FVector3f(Key.GetTranslation()));
	}

	return Track;
}

///////////////////////////////////////////////////////////////////////////////////////////////////

FAnimSequenceRootTrackCache& FAnimSequenceRootTrackCache::Get()
{
	static FAnimSequenceRootTrackCache* Instance = new FAnimSequenceRootTrackCache();
	return *Instance;
}

FAnimSequenceRootTrackCache::EResult FAnimSequenceRootTrackCache::FindOrBake(const UAnimSequence& Sequence, TSharedPtr<const FAnimSequenceRootTrack>& OutTrack)
{
	OutTrack.Reset();
	if (!Sequence.IsBoneCompressedDataValid())
	{
		return EResult::Pending;
	}

	const FKey Key(&Sequence);

	{
		FScopeLock Lock(&Mutex);
		if (const TWeakPtr<const FAnimSequenceRootTrack>* Existing = Entries.Find(Key))
		{
			OutTrack = Existing->Pin();
			if (OutTrack)
			{
				return EResult::Ready;
			}
		}
	}

	TUniquePtr<FAnimSequenceRootTrack> Baked = FAnimSequenceRootTrack::Bake(Sequence);
	if (!Baked)
	{
		return Sequence.IsBoneCompressedDataValid() ? EResult::Unavailable : EResult::Pending;
	}

	FScopeLock Lock(&Mutex);
	TWeakPtr<const FAnimSequenceRootTrack>& Entry = Entries.FindOrAdd(Key);
	OutTrack = Entry.Pin();
	if (!OutTrack)
	{
		OutTrack = TSharedPtr<const FAnimSequenceRootTrack>(Baked.Release(), [Key](const FAnimSequenceRootTrack* Track)
		{
			FAnimSequenceRootTrackCache::Get().RemoveExpired(Key);
			delete Track;
		});
		Entry = OutTrack;
	}

	return EResult::Ready;
}

void FAnimSequenceRootTrackCache::RemoveExpired(const FKey& Key)
{
	FScopeLock Lock(&Mutex);
	if (const TWeakPtr<const FAnimSequenceRootTrack>* Existing = Entries.Find(Key); Existing && !Existing->IsValid())
	{
		Entries.Remove(Key);
	}
}

int32 FAnimSequenceRootTrackCache::GetNumLiveEntries() const
{
	FScopeLock Lock(&Mutex);
	return Entries.Num();
}

///////////////////////////////////////////////////////////////////////////////////////////////////

namespace UE::AnimSequenceTrack::Private
{
	float GetSlotLength(const FRootMotionContext& Context, uint16 SequenceIndex)
	{
		return Context.Slots.IsValidIndex(SequenceIndex) ? Context.Slots[SequenceIndex].PlayLength : 0.0f;
	}

	void AccumulateSampleMotion(FRootMotionMovementParams& OutParams, const FRootMotionContext& Context, int32 SequenceIndex, double StartPosition, double DeltaPosition, bool bLooping, float Weight)
	{
		if (Weight <= 0.0f)
		{
			return;
		}

		const FRootMotionSlot* Slot = Context.Slots.IsValidIndex(SequenceIndex) ? &Context.Slots[SequenceIndex] : nullptr;
		FTransform Delta = FTransform::Identity;
		if (Slot && Slot->Track && DeltaPosition != 0.0)
		{
			Delta = Slot->Track->ExtractRootMotion(static_cast<float>(StartPosition), static_cast<float>(DeltaPosition), bLooping);
			if (Slot->bMirrored)
			{
				Delta = MirrorRootMotion(Delta, Context.MirrorAxis);
			}
		}

		OutParams.AccumulateWithBlend(Delta, Weight);
	}

	void AccumulateRequestMotion(FRootMotionMovementParams& OutParams, const FRootMotionContext& Context, const FAnimSequenceTrackPackedData& Request, double TimeA, double TimeB, float Weight)
	{
		if (Weight <= 0.0f)
		{
			return;
		}

		const EAnimSequenceTrackLoopMode LoopMode = Request.GetLoopMode();
		const bool bLooping = LoopMode == EAnimSequenceTrackLoopMode::Loop;

		if (Request.IsBlendSpace())
		{
			const float CycleLength = GetBlendSpaceCycleLength(Request, [&Context](uint16 SequenceIndex)
			{
				return GetSlotLength(Context, SequenceIndex);
			});
			const double CycleTimeA = Request.GetTimePosition(TimeA);
			const double CycleTimeB = Request.GetTimePosition(TimeB);

			for (uint32 SampleIndex = 0; SampleIndex < Request.GetNumSamples(); ++SampleIndex)
			{
				const uint16 SequenceIndex = Request.GetSampleSequenceIndex(SampleIndex);
				const float SampleLength = GetSlotLength(Context, SequenceIndex);
				const float SampleWeight = Weight * Request.GetSampleWeight(SampleIndex).GetFloat();

				double Start = 0.0;
				double Delta = 0.0;
				if (CycleLength > 0.0f)
				{
					Start = GetBlendSpaceSampleTime(Request, CycleTimeA, CycleLength, SampleLength);
					Delta = bLooping
						? (CycleTimeB - CycleTimeA) / CycleLength * SampleLength
						: GetBlendSpaceSampleTime(Request, CycleTimeB, CycleLength, SampleLength) - Start;
				}
				else
				{
					Start = FAnimSequenceTrackPackedData::WrapPosition(LoopMode, CycleTimeA, SampleLength);
					Delta = bLooping ? CycleTimeB - CycleTimeA : FAnimSequenceTrackPackedData::WrapPosition(LoopMode, CycleTimeB, SampleLength) - Start;
				}

				AccumulateSampleMotion(OutParams, Context, SequenceIndex, Start, Delta, bLooping, SampleWeight);
			}
			return;
		}

		if (Request.IsAutoPlay())
		{
			const int32 SequenceIndex = Request.GetSequenceIndex();
			const float Length = GetSlotLength(Context, static_cast<uint16>(SequenceIndex));
			const double RawA = Request.GetTimePosition(TimeA);
			const double RawB = Request.GetTimePosition(TimeB);
			const double Start = FAnimSequenceTrackPackedData::WrapPosition(LoopMode, RawA, Length);
			const double Delta = bLooping ? RawB - RawA : FAnimSequenceTrackPackedData::WrapPosition(LoopMode, RawB, Length) - Start;
			AccumulateSampleMotion(OutParams, Context, SequenceIndex, Start, Delta, bLooping, Weight);
			return;
		}

		OutParams.AccumulateWithBlend(FTransform::Identity, Weight);
	}

	bool TryAccumulateManualAdvance(FRootMotionMovementParams& OutParams, const FRootMotionContext& Context, const FAnimSequenceTrackPackedData& Target, const FAnimSequenceTrackPackedData* PreviousTarget, float Weight)
	{
		if (!PreviousTarget || !Target.IsManual() || Target.GetManualRootMotion() != EAnimSequenceTrackManualRootMotion::Advance || !PreviousTarget->IsManual()
			|| PreviousTarget->GetSequenceIndex() != Target.GetSequenceIndex())
		{
			return false;
		}

		const int32 SequenceIndex = Target.GetSequenceIndex();
		const float Length = GetSlotLength(Context, static_cast<uint16>(SequenceIndex));
		const bool bLooping = Target.GetLoopMode() == EAnimSequenceTrackLoopMode::Loop;
		const double From = PreviousTarget->GetManualPosition();
		double Delta = static_cast<double>(Target.GetManualPosition()) - From;

		if (bLooping && Length > 0.0f)
		{
			Delta = FMath::Fmod(Delta, static_cast<double>(Length));
			if (Delta > Length * 0.5)
			{
				Delta -= Length;
			}
			else if (Delta < -Length * 0.5)
			{
				Delta += Length;
			}
		}

		AccumulateSampleMotion(OutParams, Context, SequenceIndex, From, Delta, bLooping, Weight);
		return true;
	}
}

FTransform UE::AnimSequenceTrack::EvaluateLayerRootMotion(
	const FRootMotionContext& Context,
	const FAnimSequenceTrackPackedData& Target,
	const FAnimSequenceTrackBlendState* BlendState,
	const FAnimSequenceTrackPackedData* PreviousTarget,
	double TimeA,
	double TimeB)
{
	using namespace Private;

	FTransform Advance = FTransform::Identity;
	{
		FRootMotionMovementParams AdvanceParams;
		if (TryAccumulateManualAdvance(AdvanceParams, Context, Target, PreviousTarget, 1.0f))
		{
			AdvanceParams.MakeUpToFullWeight();
			Advance = AdvanceParams.GetRootMotionTransform();
		}
	}

	if (TimeB <= TimeA)
	{
		return Advance;
	}

	FRootMotionMovementParams Params;

	float TargetWeight = 1.0f;
	if (BlendState)
	{
		TargetWeight = GetBlendWeight(true, BlendState->StartTime, BlendState->Duration.GetFloat(), 0.5 * (TimeA + TimeB), false);
		if (TargetWeight > 0.0f && Target.GetRootMotionBlend() == EAnimSequenceTrackRootMotionBlend::TargetOnly)
		{
			TargetWeight = 1.0f;
		}
	}

	if (BlendState && TargetWeight < 1.0f)
	{
		AccumulateRequestMotion(Params, Context, BlendState->Source, TimeA, TimeB, 1.0f - TargetWeight);
	}

	if (TargetWeight > 0.0f)
	{
		AccumulateRequestMotion(Params, Context, Target, TimeA, TimeB, TargetWeight);
	}

	Params.MakeUpToFullWeight();
	return Params.GetRootMotionTransform() * Advance;
}

FTransform UE::AnimSequenceTrack::ComposeRootMotion(TConstArrayView<FLayerRootMotion> Layers)
{
	FQuat Rotation = FQuat::Identity;
	FVector Translation = FVector::ZeroVector;

	for (const FLayerRootMotion& Layer : Layers)
	{
		const float Weight = FMath::Clamp(Layer.Weight, 0.0f, 1.0f);
		if (Weight <= 0.0f)
		{
			continue;
		}

		Rotation = FQuat::FastLerp(Rotation, Layer.Delta.GetRotation(), Weight).GetNormalized();
		Translation = FMath::Lerp(Translation, Layer.Delta.GetTranslation(), static_cast<double>(Weight));
	}

	return FTransform(Rotation, Translation);
}

FTransform UE::AnimSequenceTrack::MirrorRootMotion(const FTransform& Delta, EAxis::Type MirrorAxis)
{
	if (MirrorAxis == EAxis::None)
	{
		return Delta;
	}

	return FTransform(
		FAnimationRuntime::MirrorQuat(Delta.GetRotation(), MirrorAxis),
		FAnimationRuntime::MirrorVector(Delta.GetTranslation(), MirrorAxis),
		Delta.GetScale3D());
}
