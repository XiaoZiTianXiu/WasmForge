// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConstraintChannel.h"
#include "MovieSceneConstraintChannelHelper.h"
#include "Constraints/MovieSceneTangentCompensationUtils.h"
#include "Channels/MovieSceneCurveChannelCommon.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "MovieSceneFwd.h"
#include "MovieSceneSection.h"
#include "Sequencer/SequencerSwitchBoundaryTracker.h"
#include "Algo/Unique.h"
#include "Containers/SortedMap.h"
#include "KeyParams.h"

template<typename ChannelType>
void FMovieSceneConstraintChannelHelper::GetFramesToCompensate(
	const FMovieSceneConstraintChannel& InActiveChannel,
	const bool InActiveValueToBeSet,
	const TOptional<FFrameNumber>& InTime,
	const TArrayView<ChannelType*>& InChannels,
	TArray<FFrameNumber>& OutFrames)
{
	using ChannelValueType = typename ChannelType::ChannelValueType;

	const bool bHasKeys = (InActiveChannel.GetNumKeys() > 0);
	const bool bInfinite = InActiveChannel.IsInfinite(); 
	
	OutFrames.Reset();

	if (InTime)
	{
		if (bInfinite)
		{
			OutFrames.Add(*InTime);
			
			// add all the frames that need transform compensation
			for (const ChannelType* InChannel: InChannels)
			{
				const TMovieSceneChannelData<const ChannelValueType> ChannelData = InChannel->GetData();
				const TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
				if (!Times.IsEmpty())
				{
					int32 NextTimeIndex = Algo::UpperBound(Times, *InTime);
					while (Times.IsValidIndex(NextTimeIndex))
					{
						OutFrames.Add(Times[NextTimeIndex++]);
					}
				}
			}
			
			// uniqueness
			OutFrames.Sort();
			OutFrames.SetNum(Algo::Unique(OutFrames));
			return;
		}

		const bool bIsActiveByDefault = InActiveChannel.GetDefault() && *InActiveChannel.GetDefault();
		if (bHasKeys && bIsActiveByDefault)
		{
			const TArrayView<const FFrameNumber> ConstraintTimes = InActiveChannel.GetTimes();
			const TArrayView<const bool> Values = InActiveChannel.GetValues();
			if (*InTime <= ConstraintTimes[0] && !Values[0])
			{
				// add all the frames that need transform compensation
				for (const ChannelType* InChannel: InChannels)
				{
					const TMovieSceneChannelData<const ChannelValueType> ChannelData = InChannel->GetData();
					const TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
					if (!Times.IsEmpty())
					{
						int32 Index = 0;
						while (Index < Times.Num() && Times[Index] < *InTime)
						{
							OutFrames.Add(Times[Index++]);
						}
					}
				}
				
				// uniqueness
				OutFrames.Sort();
				OutFrames.SetNum(Algo::Unique(OutFrames));
				
				// insert time upfront after sorting even if greater when dealing with the left side of an infinite constraint
				OutFrames.Insert(*InTime, 0);
				return;
			}
		}
		
		{
			// add the current frame
			OutFrames.Add(*InTime);
			
			// add the next frames that need transform compensation 
			for (const ChannelType* InChannel: InChannels)
			{
				const TMovieSceneChannelData<const ChannelValueType> ChannelData = InChannel->GetData();
				const TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
				if (!Times.IsEmpty())
				{
					// look for the first next key frame for this channel 
					const int32 NextTimeIndex = Algo::UpperBound(Times, *InTime);
					if (Times.IsValidIndex(NextTimeIndex))
					{
						// store the time while the state is different
						for (int32 Index = NextTimeIndex; Index < Times.Num(); ++Index)
						{
							if (!bHasKeys)
							{
								OutFrames.Add(Times[Index]);
							}
							else
							{
								bool NextValue = false; InActiveChannel.Evaluate(Times[Index], NextValue);
								if (NextValue == InActiveValueToBeSet)
								{
									break;
								}
								OutFrames.Add(Times[Index]);
							}
						}
					}
				}
			}	
		}
	}
	else
	{
		for (const ChannelType* InChannel: InChannels)
		{
			const TMovieSceneChannelData<const ChannelValueType> ChannelData = InChannel->GetData();
			OutFrames.Append(ChannelData.GetTimes());
		}
	}

	// uniqueness
	OutFrames.Sort();
	OutFrames.SetNum(Algo::Unique(OutFrames));
}

template< typename ChannelType >
void FMovieSceneConstraintChannelHelper::GetFramesAfter(
	const FMovieSceneConstraintChannel& InActiveChannel,
	const FFrameNumber& InTime,
	const TArrayView<ChannelType*>& InChannels,
	TArray<FFrameNumber>& OutFrames)
{
	using ChannelValueType = typename ChannelType::ChannelValueType;
	
	OutFrames.Reset();
	
	const TMovieSceneChannelData<const bool> ConstraintChannelData = InActiveChannel.GetData();
	const int32 KeyIndex = ConstraintChannelData.FindKey(InTime);
	if (!ConstraintChannelData.GetTimes().IsValidIndex(KeyIndex))
	{
		return;
	}

	const bool CurrentValue = ConstraintChannelData.GetValues()[KeyIndex];
	
	// compute last frame to compensate
	auto GetEndOfCompensationTime = [KeyIndex](const TMovieSceneChannelData<const bool>& InData)
	{
		const TArrayView<const bool> Values = InData.GetValues();
		const TArrayView<const FFrameNumber> Times = InData.GetTimes();

		const bool CurrentValue = Values[KeyIndex];
		for (int32 NextIndex = KeyIndex+1; NextIndex < Times.Num(); ++NextIndex)
		{
			if (Values[NextIndex] != CurrentValue)
			{
				return TOptional<FFrameNumber>(Times[NextIndex]);
			}
		}
		return TOptional<FFrameNumber>();
	};
	const TOptional<FFrameNumber> EndOfCompensationTime = GetEndOfCompensationTime(ConstraintChannelData);

	const bool bHasEndTime = EndOfCompensationTime.IsSet();
	
	// add the current frame
	OutFrames.Add(InTime);

	// add the next frames that need transform compensation 
	for (const ChannelType* InChannel: InChannels)
	{
		const TMovieSceneChannelData<const ChannelValueType> ChannelData = InChannel->GetData();
		const TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
		if (!Times.IsEmpty())
		{
			// look for the first next key frame for this channel 
			const int32 NextTimeIndex = Algo::UpperBound(Times, InTime);
			if (Times.IsValidIndex(NextTimeIndex))
			{
				// store the time while the state is different
				for (int32 Index = NextTimeIndex; Index < Times.Num(); ++Index)
				{
					if (!bHasEndTime || Times[Index] < EndOfCompensationTime.GetValue() )
					{
						OutFrames.Add(Times[Index]);
					}
				}
			}
		}
	}

	// uniqueness
	OutFrames.Sort();
	OutFrames.SetNum(Algo::Unique(OutFrames));
}

template< typename ChannelType >
void FMovieSceneConstraintChannelHelper::GetFramesWithinActiveState(
	const FMovieSceneConstraintChannel& InActiveChannel,
	const TArrayView<ChannelType*>& InChannels,
	TArray<FFrameNumber>& OutFrames)
{
	using ChannelValueType = typename ChannelType::ChannelValueType;
	
	OutFrames.Reset();
	
	const TMovieSceneChannelData<const bool> ConstraintChannelData = InActiveChannel.GetData();
	const TArrayView<const FFrameNumber>& ActiveTimes = ConstraintChannelData.GetTimes();
	const bool bInfinite = InActiveChannel.IsInfinite();
	if (ActiveTimes.IsEmpty() && !bInfinite)
	{
		return;
	}

	if (bInfinite)
	{
		for (const ChannelType* InChannel: InChannels)
		{
			const TMovieSceneChannelData<const ChannelValueType> ChannelData = InChannel->GetData();
			OutFrames.Append(ChannelData.GetTimes());
		}
	}
	else
	{
		const FFrameNumber& FirstTime = ActiveTimes[0];
		const FFrameNumber& LastTime = ActiveTimes.Last();
		
		// add active times
		for (int32 Index = 0; Index < ActiveTimes.Num(); ++Index)
		{
			OutFrames.Add(ActiveTimes[Index]);
		}

		const bool bIsLastStateInactive = ConstraintChannelData.GetValues().Last() == false; 

		// add frames where the constraint is active 
		for (const ChannelType* InChannel: InChannels)
		{
			const TMovieSceneChannelData<const ChannelValueType> ChannelData = InChannel->GetData();
			const TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
			if (!Times.IsEmpty())
			{
				// look for the first next key frame for this channel 
				const int32 NextTimeIndex = Algo::UpperBound(Times,FirstTime);
				if (Times.IsValidIndex(NextTimeIndex))
				{
					// store the time is the state is active
					for (int32 Index = NextTimeIndex; Index < Times.Num(); ++Index)
					{
						bool bIsActive = false;
						InActiveChannel.Evaluate(Times[Index], bIsActive);
						if (bIsActive)
						{
							OutFrames.Add(Times[Index]);
						}

						if (bIsLastStateInactive && Times[Index] > LastTime)
						{
							break;
						}
					}
				}
			}
		}
	}

	// uniqueness
	OutFrames.Sort();
	OutFrames.SetNum(Algo::Unique(OutFrames));
}

template< typename ChannelType >
void FMovieSceneConstraintChannelHelper::MoveTransformKeys(
	const TArrayView<ChannelType*>& InChannels,
	const FFrameNumber& InCurrentTime,
	const FFrameNumber& InNextTime)
{
	const FFrameNumber Delta = InNextTime - InCurrentTime;
	if (Delta == 0)
	{
		return;
	}
	
	for (ChannelType* Channel: InChannels)
	{
		TMovieSceneChannelData<typename ChannelType::ChannelValueType> Data = Channel->GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		const int32 NumTimes = Times.Num();

		if (Delta > 0) //if we are moving keys positively in time we start from end frames and move them so we can use indices
		{
			for (int32 KeyIndex = NumTimes - 1; KeyIndex >= 0; --KeyIndex)
			{
				const FFrameNumber& Frame = Times[KeyIndex];
				const FFrameNumber AbsDiff = FMath::Abs(Frame - InCurrentTime);
				if (AbsDiff<= 1)
				{
					Data.MoveKey(KeyIndex, Frame + Delta);
				}
			}
		}
		else
		{
			for (int32 KeyIndex = 0; KeyIndex < NumTimes; ++KeyIndex)
			{
				const FFrameNumber& Frame = Times[KeyIndex];
				const FFrameNumber AbsDiff = FMath::Abs( Frame - InCurrentTime);
				if (AbsDiff <= 1)
				{
					Data.MoveKey(KeyIndex, Frame + Delta);
				}
			}
		}
	}
}

template< typename ChannelType >
void FMovieSceneConstraintChannelHelper::DeleteTransformKeys(
	const TArrayView<ChannelType*>& InChannels,
	const FFrameNumber& InTime)
{
	for (ChannelType* Channel: InChannels)
	{
		TMovieSceneChannelData<typename ChannelType::ChannelValueType> Data = Channel->GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		
		const int32 KeyIndex = Algo::LowerBound(Times, InTime);
		if (Times.IsValidIndex(KeyIndex) && Times[KeyIndex] == InTime)
		{
			Data.RemoveKey(KeyIndex);
		}
	}
}


template< typename ChannelType >
void FMovieSceneConstraintChannelHelper::ChangeKeyInterpolation(
	const TArrayView<ChannelType*>& InChannels,
	const FFrameNumber& InTime,
	EMovieSceneKeyInterpolation KeyInterpolation)
{
	using ChannelValueType = typename ChannelType::ChannelValueType;
	TEnumAsByte<ERichCurveInterpMode> InterpMode = RCIM_Cubic;
	TEnumAsByte<ERichCurveTangentMode> TangentMode = RCTM_Auto;
	
	switch (KeyInterpolation)
	{
		case EMovieSceneKeyInterpolation::SmartAuto:
		{
			InterpMode = RCIM_Cubic;
			TangentMode = RCTM_SmartAuto;
			break;
		}
		case EMovieSceneKeyInterpolation::Auto:
		{
			InterpMode = RCIM_Cubic;
			TangentMode = RCTM_Auto;
			break;
		}
		case EMovieSceneKeyInterpolation::User:
		{
			InterpMode = RCIM_Cubic;
			TangentMode = RCTM_User;
			break;
		}
		case EMovieSceneKeyInterpolation::Break:
		{
			InterpMode = RCIM_Cubic;
			TangentMode = RCTM_Break;
			break;
		}
		case EMovieSceneKeyInterpolation::Linear:
		{
			InterpMode = RCIM_Linear;
			break;
		}
		case EMovieSceneKeyInterpolation::Constant:
		{
			InterpMode = RCIM_Constant;
			break;
		}
	};
	for (ChannelType* Channel : InChannels)
	{
		TMovieSceneChannelData<ChannelValueType> ChannelInterface = Channel->GetData();
		const TArrayView<const FFrameNumber> Times = ChannelInterface.GetTimes();
		const int32 KeyIndex = Algo::LowerBound(Times, InTime);
		TArrayView<ChannelValueType> Values = ChannelInterface.GetValues();
		if (Times.IsValidIndex(KeyIndex) && Times[KeyIndex] == InTime && Values.IsValidIndex(KeyIndex))
		{
			Values[KeyIndex].InterpMode = InterpMode;
			Values[KeyIndex].TangentMode = TangentMode;
		}
	}
}

template< typename ChannelType >
TArray<FFrameNumber> FMovieSceneConstraintChannelHelper::GetTransformTimes(
	const TArrayView<ChannelType*>& InChannels,
	const FFrameNumber& StartTime,
	const FFrameNumber& EndTime)
{
	TSortedMap<FFrameNumber, FFrameNumber> FrameSet;
	TRange<FFrameNumber> WithinRange(0, 0);
	WithinRange.SetLowerBoundValue(StartTime);
	WithinRange.SetUpperBoundValue(EndTime);
	TArray<FFrameNumber> KeyTimes;
	TArray<FKeyHandle> KeyHandles;
	for (ChannelType* Channel : InChannels)
	{
		TMovieSceneChannelData<typename ChannelType::ChannelValueType> Data = Channel->GetData();
		KeyTimes.SetNum(0);
		KeyHandles.SetNum(0);
		Data.GetKeys(WithinRange, &KeyTimes,&KeyHandles);
		for (const FFrameNumber& FrameNumber : KeyTimes)
		{
			FrameSet.Add(FrameNumber,FrameNumber);
		}
	}
	TArray<FFrameNumber> Frames;
	FrameSet.GenerateKeyArray(Frames);
	return Frames;
}

template< typename ChannelType >
void FMovieSceneConstraintChannelHelper::DeleteTransformTimes(
	const TArrayView<ChannelType*>& InChannels,
	const FFrameNumber& StartTime,
	const FFrameNumber& EndTime,
	EMovieSceneTransformChannel InChannelsToKey)
{
	// nothing to process or invalid channels array 
	const int32 NumChannels = InChannels.Num();
	if (NumChannels == 0 || NumChannels > 9)
	{
		return;
	}
	
	TRange<FFrameNumber> WithinRange(0, 0);
	WithinRange.SetLowerBoundValue(StartTime);
	WithinRange.SetUpperBoundValue(EndTime);
	
	auto ProcessAllChannels = [&WithinRange, InChannels]()
	{
		TArray<FFrameNumber> KeyTimes;
		TArray<FKeyHandle> KeyHandles;
			
		for (ChannelType* Channel : InChannels)
		{
			TMovieSceneChannelData<typename ChannelType::ChannelValueType> Data = Channel->GetData();
			KeyTimes.SetNum(0);
			KeyHandles.SetNum(0);
			Data.GetKeys(WithinRange, &KeyTimes, &KeyHandles);
			Data.DeleteKeys(KeyHandles);
		}
	};
	
	// process all channels
	if (InChannelsToKey == EMovieSceneTransformChannel::AllTransform)
	{
		return ProcessAllChannels();
	}

	const bool bProcessTranslation = EnumHasAllFlags(InChannelsToKey, EMovieSceneTransformChannel::Translation);
	const bool bProcessRotation = EnumHasAllFlags(InChannelsToKey, EMovieSceneTransformChannel::Rotation);
	const bool bProcessScale = EnumHasAllFlags(InChannelsToKey, EMovieSceneTransformChannel::Scale);
	if (!(bProcessTranslation || bProcessRotation || bProcessScale))
	{
		// nothing to process
		return;
	}

	TArray<uint32> ChannelsIndexToProcess;
	if (bProcessTranslation)
	{
		ChannelsIndexToProcess.Append({0, 1, 2});
	}
	if (bProcessRotation)
	{
		ChannelsIndexToProcess.Append({3, 4, 5});
	}
	if (bProcessScale)
	{
		ChannelsIndexToProcess.Append({6, 7, 8});
	}
	const int32 NumChannelToProcess = ChannelsIndexToProcess.Num();
	
	// process all channels
	if (NumChannelToProcess == NumChannels)
	{
		return ProcessAllChannels();
	}
	
	if (!ensureAlways(NumChannels == 9))
	{
		// if NumChannelToProcess != NumChannels and NumChannels is lower than 9 then we don't know what to remove...
		return;
	}
	
	TArray<FFrameNumber> KeyTimes;
	TArray<FKeyHandle> KeyHandles;
	for (const int32 ChannelIndex : ChannelsIndexToProcess)
	{
		if (InChannels.IsValidIndex(ChannelIndex))
		{
			ChannelType* Channel = InChannels[ChannelIndex];
			TMovieSceneChannelData<typename ChannelType::ChannelValueType> Data = Channel->GetData();
			KeyTimes.SetNum(0);
			KeyHandles.SetNum(0);
			Data.GetKeys(WithinRange, &KeyTimes, &KeyHandles);
			Data.DeleteKeys(KeyHandles);
		}
	}
}

// FMovieSceneConstraintTangentCacheEntry is declared in MovieSceneTangentCompensationUtils.h
// so the compensation utility can operate on it without pulling in this template inl.

template<typename ChannelType>
void EvaluateTangentAtThisTime(int32 ChannelIndex, int32 NumChannels,
	UMovieSceneSection* Section,
	FFrameNumber Time,
	TArray<FMovieSceneConstraintTangentCacheEntry>& OutTangents)
{
	using ChannelValueType = typename ChannelType::ChannelValueType;

	// NOTE this might be moved to FMovieSceneFloatChannel
	auto EvaluateTangent = [](const ChannelType* InChannel, FFrameNumber InTime)
	{
		FMovieSceneConstraintTangentCacheEntry OutEntry;

		const TMovieSceneChannelData<const ChannelValueType> ChannelInterface = InChannel->GetData();
		const TArrayView<const FFrameNumber> Times = ChannelInterface.GetTimes();
		const TArrayView<const ChannelValueType> Values = ChannelInterface.GetValues();

		// OLD (pre-compensation) value at this frame; CompensateRotationTangents reconstructs the old rotation from it.
		{
			float ValueAtTime = 0.f;
			InChannel->Evaluate(InTime, ValueAtTime);
			OutEntry.Value = ValueAtTime;
		}

		// Capture the predecessor key's curve type (largest index with Times[i] <= InTime).
		if (Times.Num() > 0 && Values.Num() == Times.Num())
		{
			const int32 PredIndex = Algo::UpperBound(Times, InTime) - 1;
			if (Times.IsValidIndex(PredIndex))
			{
				OutEntry.TangentMode     = Values[PredIndex].TangentMode;
				OutEntry.InterpMode      = Values[PredIndex].InterpMode;
				OutEntry.bHasPreviousKey = true;
			}
		}

		// Need at least two keys to evaluate a derivative
		if (Times.Num() < 2)
		{
			return OutEntry;
		}

		// look around to get the closest key tangent if fairly close
		const int32 Tolerance = static_cast<int32>(InChannel->GetTickResolution().AsDecimal() * 0.01);
		// NOTE FindKey might return Times.Num() (see AlgoImpl::LowerBoundInternal)
		const int32 ExistingIndex = ChannelInterface.FindKey(InTime, Tolerance);
		if (Times.IsValidIndex(ExistingIndex) && Values.IsValidIndex(ExistingIndex))
		{
			const FFrameNumber& KeyTime = Times[ExistingIndex];
			const int32 DiffToKey = InTime.Value - KeyTime.Value;

			// if the closest key is within a threshold, we use it's tangent directly instead of computing one
			if (FMath::Abs(DiffToKey) <= Tolerance)
			{
				const ChannelValueType Value = Values[ExistingIndex];
				if (DiffToKey == 0)
				{
					OutEntry.Tangent = Value.Tangent;
					return OutEntry;
				}

				FMovieSceneTangentData Tangent = Value.Tangent;
				if (DiffToKey < 0) // pretty close to the next key
				{
					Tangent.LeaveTangent = 0.f;
				}
				else // pretty close to the previous key
				{
					Tangent.ArriveTangent = 0.f;
				}
				OutEntry.Tangent = Tangent;
				return OutEntry;
			}
		}

		// compute tangent using central difference
		// NOTE we may wanna compute a backward / forward difference instead
		// FMath::Max(1, ...) guards the divisor below: AsDecimal()*0.1 can truncate to 0 at very small tick resolutions.
		const int32 Delta = FMath::Max(1, static_cast<int32>(InChannel->GetTickResolution().AsDecimal() * 0.1));

		float PrevValue = 0.f; InChannel->Evaluate(InTime - Delta, PrevValue);
		float NextValue = 0.f; InChannel->Evaluate(InTime + Delta, NextValue);
		const float TangentValue = (NextValue - PrevValue) / (2.f * Delta);

		OutEntry.Tangent.ArriveTangent = TangentValue;
		OutEntry.Tangent.LeaveTangent  = TangentValue;

		return OutEntry;
	};


	// compute and store tangents
	OutTangents.SetNum(NumChannels);

	const TArrayView<ChannelType*> Channels = Section->GetChannelProxy().GetChannels<ChannelType>();
	// Bounds-check the channel range (parity with SetTangentsAtThisTime) before indexing Channels[ChannelIndex].
	if (NumChannels <= 0 || !Channels.IsValidIndex(ChannelIndex) || !Channels.IsValidIndex(ChannelIndex + NumChannels - 1))
	{
		return;
	}
	for (int32 Index = 0; Index < NumChannels; ++Index, ++ChannelIndex)
	{
		OutTangents[Index] = EvaluateTangent(Channels[ChannelIndex], Time);
	}
}

// NOTE we may pass an enum to tell which tangent we wanna set (arrive, leave, both)
template<typename ChannelType>
void SetTangentsAtThisTime(int32 ChannelIndex,
	int32 NumChannels,
	UMovieSceneSection* Section,
	FFrameNumber Time,
	const TArray<FMovieSceneConstraintTangentCacheEntry>& InTangents)
{
	using ChannelValueType = typename ChannelType::ChannelValueType;

	if (!Section)
	{
		return;
	}

	if (!InTangents.IsValidIndex(NumChannels-1))
	{
		return;
	}

	const TArrayView<ChannelType*> Channels = Section->GetChannelProxy().GetChannels<ChannelType>();
	if (!Channels.IsValidIndex(ChannelIndex) || !Channels.IsValidIndex(ChannelIndex+NumChannels-1))
	{
		return;
	}

	TArray<ChannelType*, TInlineAllocator<16>> ChannelsToAutoSet;

	for (int32 Index = 0; Index < NumChannels; ++Index, ++ChannelIndex)
	{
		TMovieSceneChannelData<ChannelValueType> ChannelInterface = Channels[ChannelIndex]->GetData();
		TArrayView<ChannelValueType> Values = ChannelInterface.GetValues();
		const int32 KeyIndex = ChannelInterface.FindKey(Time);
		if (KeyIndex != INDEX_NONE && Values.IsValidIndex(KeyIndex))
		{
			const FMovieSceneConstraintTangentCacheEntry& Entry = InTangents[Index];

			// No predecessor, or predecessor already user/break: write the captured tangent and force RCTM_Break.
			const bool bForceBreak = !Entry.bHasPreviousKey
				|| Entry.TangentMode == RCTM_User
				|| Entry.TangentMode == RCTM_Break;
			// Inherit the predecessor's curve type only when AutoSetTangents can recompute it (auto/smart-auto/linear); else keep the sampled tangent.
			const bool bHasPreviousKey = Values.IsValidIndex(KeyIndex - 1);
			const ERichCurveTangentMode PrevTangentMode = bHasPreviousKey ? Values[KeyIndex - 1].TangentMode.GetValue() : RCTM_Break;
			const ERichCurveInterpMode  PrevInterpMode  = bHasPreviousKey ? Values[KeyIndex - 1].InterpMode.GetValue()  : RCIM_Cubic;
			const bool bInheritType = bHasPreviousKey
				&& (PrevTangentMode == RCTM_Auto
					|| PrevTangentMode == RCTM_SmartAuto
					|| PrevInterpMode == RCIM_Linear);
			ChannelValueType& Value = Values[KeyIndex];
			if (bForceBreak)
			{
				Value.Tangent.ArriveTangent = Entry.Tangent.ArriveTangent;
				Value.Tangent.LeaveTangent  = Entry.Tangent.LeaveTangent;
				// Respect an explicit User TangentMode from the entry; otherwise force RCTM_Break.
				Value.TangentMode           = (Entry.TangentMode == RCTM_User) ? RCTM_User : RCTM_Break;
			}
			else
			{
				// Inherit the predecessor's curve type when AutoSetTangents can recompute it; else keep the captured mode.
				Value.TangentMode = bInheritType ? PrevTangentMode : Entry.TangentMode;
				Value.InterpMode  = bInheritType ? PrevInterpMode  : Entry.InterpMode;
				ChannelsToAutoSet.AddUnique(Channels[ChannelIndex]);
			}
		}
	}

	for (ChannelType* Channel : ChannelsToAutoSet)
	{
		Channel->AutoSetTangents();
	}
}
namespace UE::MovieScene::TangentCompensation
{
	// Batched translation tangent compensation: re-express User/Break tangents into the new parent space by transforming each
	// RATE as a VECTOR (rot+scale, no translation) OldParentToWorld->NewParentToWorld; call per-frame. Returns true if compensated.
	template<typename ChannelType>
	bool CompensateTranslationTangents(
		UMovieSceneSection* Section,
		int32 TranslationChannelIndex,
		TArrayView<const FFrameNumber> Times,
		TArrayView<const TArray<FMovieSceneConstraintTangentCacheEntry>> CapturedTangentsPerFrame,
		const FTransform& OldParentToWorld,
		const FTransform& NewParentToWorld)
	{
		using ChannelValueType = typename ChannelType::ChannelValueType;

		if (!Section || Times.IsEmpty() || TranslationChannelIndex < 0)
		{
			return false;
		}

		const TArrayView<ChannelType*> Channels = Section->GetChannelProxy().template GetChannels<ChannelType>();
		if (!Channels.IsValidIndex(TranslationChannelIndex) || !Channels.IsValidIndex(TranslationChannelIndex + 2))
		{
			return false;
		}

		if (FMath::IsNearlyZero(NewParentToWorld.GetDeterminant()))
		{
			UE_LOGF(LogMovieScene, Warning,
				"Tangent compensation skipped: new parent transform is non-invertible.");
			return false;
		}

		static const TCHAR* AxisNames[3] = { TEXT("X"), TEXT("Y"), TEXT("Z") };

		auto TangentModeName = [](ERichCurveTangentMode Mode) -> const TCHAR*
		{
			switch (Mode)
			{
				case RCTM_Auto:      return TEXT("Auto");
				case RCTM_User:      return TEXT("User");
				case RCTM_Break:     return TEXT("Break");
				case RCTM_None:      return TEXT("None");
				case RCTM_SmartAuto: return TEXT("SmartAuto");
				default:             return TEXT("Unknown");
			}
		};
		auto InterpModeName = [](ERichCurveInterpMode Mode) -> const TCHAR*
		{
			switch (Mode)
			{
				case RCIM_Linear:   return TEXT("Linear");
				case RCIM_Constant: return TEXT("Constant");
				case RCIM_Cubic:    return TEXT("Cubic");
				case RCIM_None:     return TEXT("None");
				default:            return TEXT("Unknown");
			}
		};

		bool bAnyCompensated = false;

		for (int32 FrameIdx = 0; FrameIdx < Times.Num(); ++FrameIdx)
		{
			const FFrameNumber Time = Times[FrameIdx];
			if (!CapturedTangentsPerFrame.IsValidIndex(FrameIdx))
			{
				continue;
			}
			const TArray<FMovieSceneConstraintTangentCacheEntry>& Cache = CapturedTangentsPerFrame[FrameIdx];
			if (Cache.Num() < 3)
			{
				continue;
			}

			// Trigger: at least one X/Y/Z predecessor must be User or Break.
			const bool bAnyUserOrBreak =
				(Cache[0].bHasPreviousKey && (Cache[0].TangentMode == RCTM_User || Cache[0].TangentMode == RCTM_Break)) ||
				(Cache[1].bHasPreviousKey && (Cache[1].TangentMode == RCTM_User || Cache[1].TangentMode == RCTM_Break)) ||
				(Cache[2].bHasPreviousKey && (Cache[2].TangentMode == RCTM_User || Cache[2].TangentMode == RCTM_Break));
			if (!bAnyUserOrBreak)
			{
				continue;
			}

			// Source tangents from the captured cache (OLD local space); these are value-per-tick RATES, not positions.
			const FVector LocalArrive(
				Cache[0].Tangent.ArriveTangent,
				Cache[1].Tangent.ArriveTangent,
				Cache[2].Tangent.ArriveTangent);
			const FVector LocalLeave(
				Cache[0].Tangent.LeaveTangent,
				Cache[1].Tangent.LeaveTangent,
				Cache[2].Tangent.LeaveTangent);

			// Re-express each RATE in the new parent space as a VECTOR (rot+scale, no translation) = linear part of NewParent^-1*OldParent; independent of absolute value.
			const FVector NewArrive =
				NewParentToWorld.InverseTransformVector(OldParentToWorld.TransformVector(LocalArrive));
			const FVector NewLeave =
				NewParentToWorld.InverseTransformVector(OldParentToWorld.TransformVector(LocalLeave));

			// Write back per axis.
			bool bWroteAnyAxis = false;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				ChannelType* Channel = Channels[TranslationChannelIndex + Axis];
				TMovieSceneChannelData<ChannelValueType> ChannelData = Channel->GetData();
				const int32 KeyIdx = ChannelData.FindKey(Time);
				if (KeyIdx == INDEX_NONE)
				{
					continue;
				}

				TArrayView<ChannelValueType> Values = ChannelData.GetValues();
				ChannelValueType& Value = Values[KeyIdx];

				Value.Tangent.ArriveTangent = static_cast<float>(NewArrive[Axis]);
				Value.Tangent.LeaveTangent  = static_cast<float>(NewLeave[Axis]);

				const ERichCurveTangentMode NewMode =
					FMath::IsNearlyEqual(Value.Tangent.ArriveTangent, Value.Tangent.LeaveTangent)
						? RCTM_User
						: RCTM_Break;

				const FMovieSceneConstraintTangentCacheEntry& Entry = Cache[Axis];
				const ERichCurveTangentMode PrevTangentMode = Entry.bHasPreviousKey ? Entry.TangentMode : RCTM_Auto;
				const ERichCurveInterpMode  PrevInterpMode  = Entry.bHasPreviousKey ? Entry.InterpMode  : RCIM_Cubic;

				const bool bWasAutoLikeOrLinear = !Entry.bHasPreviousKey
					|| PrevTangentMode == RCTM_Auto
					|| PrevTangentMode == RCTM_SmartAuto
					|| PrevTangentMode == RCTM_None
					|| PrevInterpMode  == RCIM_Linear;

				if (bWasAutoLikeOrLinear)
				{
					UE_LOGF(LogMovieScene, Warning,
						"Tangent compensation at frame %d: flipping %ls axis from %ls/%ls to %ls/Cubic "
						"(other translation channels at this frame are User/Break, so this axis's tangent is being baked).",
						Time.Value, AxisNames[Axis],
						TangentModeName(PrevTangentMode), InterpModeName(PrevInterpMode),
						TangentModeName(NewMode));
				}

				Value.TangentMode = NewMode;
				Value.InterpMode  = RCIM_Cubic;
				bWroteAnyAxis     = true;
			}

			bAnyCompensated = bAnyCompensated || bWroteAnyAxis;
		}

		return bAnyCompensated;
	}

	// Batched rotation tangent compensation: like CompensateTranslationTangents but for the three Euler-rotation channels;
	// maps Euler-rate tangents by the reparent Jacobian. RotationCacheStartIndex=cache offset; call per-frame. Returns true if compensated.
	template<typename ChannelType>
	bool CompensateRotationTangents(
		UMovieSceneSection* Section,
		int32 RotationChannelIndex,
		int32 RotationCacheStartIndex,
		TArrayView<const FFrameNumber> Times,
		TArrayView<const TArray<FMovieSceneConstraintTangentCacheEntry>> CapturedTangentsPerFrame,
		const FTransform& OldParentToWorld,
		const FTransform& NewParentToWorld)
	{
		using ChannelValueType = typename ChannelType::ChannelValueType;

		if (!Section || Times.IsEmpty() || RotationChannelIndex < 0 || RotationCacheStartIndex < 0)
		{
			return false;
		}
		const bool bSkipOneTickPairs = IsSwitchBoundaryTickShorterThanFrame(Section);

		const TArrayView<ChannelType*> Channels = Section->GetChannelProxy().template GetChannels<ChannelType>();
		if (!Channels.IsValidIndex(RotationChannelIndex) || !Channels.IsValidIndex(RotationChannelIndex + 2))
		{
			return false;
		}

		static const TCHAR* AxisNames[3] = { TEXT("Roll"), TEXT("Pitch"), TEXT("Yaw") };

		auto TangentModeName = [](ERichCurveTangentMode Mode) -> const TCHAR*
		{
			switch (Mode)
			{
				case RCTM_Auto:      return TEXT("Auto");
				case RCTM_User:      return TEXT("User");
				case RCTM_Break:     return TEXT("Break");
				case RCTM_None:      return TEXT("None");
				case RCTM_SmartAuto: return TEXT("SmartAuto");
				default:             return TEXT("Unknown");
			}
		};
		auto InterpModeName = [](ERichCurveInterpMode Mode) -> const TCHAR*
		{
			switch (Mode)
			{
				case RCIM_Linear:   return TEXT("Linear");
				case RCIM_Constant: return TEXT("Constant");
				case RCIM_Cubic:    return TEXT("Cubic");
				case RCIM_None:     return TEXT("None");
				default:            return TEXT("Unknown");
			}
		};

		const FQuat OldRotation = OldParentToWorld.GetRotation();
		const FQuat NewRotation = NewParentToWorld.GetRotation();

		// World rotation is preserved, so local rotation maps by constant left-multiply Delta = NewRot^-1*OldRot (Euler tangents transform by its Jacobian; axis order Roll/Pitch/Yaw).
		const FQuat Delta = NewRotation.Inverse() * OldRotation;

		auto EulerVecToQuat = [](const FVector& InEuler) -> FQuat
		{
			return FRotator(InEuler[1], InEuler[2], InEuler[0]).Quaternion();
		};
		auto QuatToEulerVec = [](const FQuat& InQuat) -> FVector
		{
			const FRotator R = InQuat.Rotator();
			return FVector(R.Roll, R.Pitch, R.Yaw);
		};
		// Map an OLD-local Euler vector through the reparent into NEW-local Euler, wound onto InRef's branch.
		auto MapEuler = [&Delta, &EulerVecToQuat, &QuatToEulerVec](const FVector& InEuler, const FVector& InRef) -> FVector
		{
			FVector Out = QuatToEulerVec(Delta * EulerVecToQuat(InEuler));
			for (int32 C = 0; C < 3; ++C)
			{
				FMath::WindRelativeAnglesDegrees(InRef[C], Out[C]);
			}
			return Out;
		};

		bool bAnyCompensated = false;

		for (int32 FrameIdx = 0; FrameIdx < Times.Num(); ++FrameIdx)
		{
			const FFrameNumber Time = Times[FrameIdx];
			if (!CapturedTangentsPerFrame.IsValidIndex(FrameIdx))
			{
				continue;
			}
			const TArray<FMovieSceneConstraintTangentCacheEntry>& Cache = CapturedTangentsPerFrame[FrameIdx];
			if (Cache.Num() < RotationCacheStartIndex + 3)
			{
				continue;
			}

			const FMovieSceneConstraintTangentCacheEntry& EntryX = Cache[RotationCacheStartIndex + 0];
			const FMovieSceneConstraintTangentCacheEntry& EntryY = Cache[RotationCacheStartIndex + 1];
			const FMovieSceneConstraintTangentCacheEntry& EntryZ = Cache[RotationCacheStartIndex + 2];

			// Trigger: at least one rotation-axis predecessor must be User or Break.
			const bool bAnyUserOrBreak =
				(EntryX.bHasPreviousKey && (EntryX.TangentMode == RCTM_User || EntryX.TangentMode == RCTM_Break)) ||
				(EntryY.bHasPreviousKey && (EntryY.TangentMode == RCTM_User || EntryY.TangentMode == RCTM_Break)) ||
				(EntryZ.bHasPreviousKey && (EntryZ.TangentMode == RCTM_User || EntryZ.TangentMode == RCTM_Break));
			if (!bAnyUserOrBreak)
			{
				// Euler winding relative to the previous key (skip the first frame).
				if (FrameIdx > 0)
				{
					for (int32 Axis = 0; Axis < 3; ++Axis)
					{
						ChannelType* Channel = Channels[RotationChannelIndex + Axis];
						TMovieSceneChannelData<ChannelValueType> ChannelData = Channel->GetData();
						const int32 KeyIdx = ChannelData.FindKey(Time);
						if (KeyIdx == INDEX_NONE)
						{
							continue;
						}

						TArrayView<ChannelValueType> Values = ChannelData.GetValues();
						ChannelValueType& Value = Values[KeyIdx];
						const TArrayView<const FFrameNumber> ChannelTimes = ChannelData.GetTimes();
						const int32 PredKeyIdx = Algo::LowerBound(ChannelTimes, Time) - 1;
						// Skip a predecessor only 1 tick away (start fresh there).
						if (ChannelTimes.IsValidIndex(PredKeyIdx) && (!bSkipOneTickPairs || (Time - ChannelTimes[PredKeyIdx]).Value > 1))
						{
							FMath::WindRelativeAnglesDegrees(Values[PredKeyIdx].Value, Value.Value);
						}
					}
				}

				// No rotation-axis predecessor is User/Break: only wind above; leave Auto/SmartAuto/Linear for AutoSetTangents.
				continue;
			}

			// OLD-local Euler value and tangents (axis 0=Roll, 1=Pitch, 2=Yaw); value is the pre-compensation value captured earlier.
			const FVector VOld(EntryX.Value, EntryY.Value, EntryZ.Value);
			const FVector OldArrive(EntryX.Tangent.ArriveTangent, EntryY.Tangent.ArriveTangent, EntryZ.Tangent.ArriveTangent);
			const FVector OldLeave (EntryX.Tangent.LeaveTangent,  EntryY.Tangent.LeaveTangent,  EntryZ.Tangent.LeaveTangent);

			// Build the Euler reparent Jacobian at VOld by finite-differencing each axis (each column couples all three axes as a whole rotation).
			const FVector NewVal = QuatToEulerVec(Delta * EulerVecToQuat(VOld));
			constexpr double Eps = 0.05; // degrees
			FVector JCol[3];
			for (int32 Col = 0; Col < 3; ++Col)
			{
				FVector Perturbed = VOld;
				Perturbed[Col] += Eps;
				JCol[Col] = (MapEuler(Perturbed, NewVal) - NewVal) / Eps;
			}

			// Jacobian-mapped tangent NewTangent = J*OldTangent (a rate/slope, independent of the key value; do NOT add any value offset -- that was the old blow-up bug).
			const FVector NewArrive = JCol[0] * OldArrive[0] + JCol[1] * OldArrive[1] + JCol[2] * OldArrive[2];
			const FVector NewLeave  = JCol[0] * OldLeave[0]  + JCol[1] * OldLeave[1]  + JCol[2] * OldLeave[2];

			bool bWroteAnyAxis = false;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				ChannelType* Channel = Channels[RotationChannelIndex + Axis];
				TMovieSceneChannelData<ChannelValueType> ChannelData = Channel->GetData();
				const int32 KeyIdx = ChannelData.FindKey(Time);
				if (KeyIdx == INDEX_NONE)
				{
					continue;
				}

				TArrayView<ChannelValueType> Values = ChannelData.GetValues();
				ChannelValueType& Value = Values[KeyIdx];

				Value.Tangent.ArriveTangent = static_cast<float>(NewArrive[Axis]);
				Value.Tangent.LeaveTangent  = static_cast<float>(NewLeave[Axis]);

				const ERichCurveTangentMode NewMode =
					FMath::IsNearlyEqual(Value.Tangent.ArriveTangent, Value.Tangent.LeaveTangent)
						? RCTM_User
						: RCTM_Break;

				const FMovieSceneConstraintTangentCacheEntry& Entry = Cache[RotationCacheStartIndex + Axis];
				const ERichCurveTangentMode PrevTangentMode = Entry.bHasPreviousKey ? Entry.TangentMode : RCTM_Auto;
				const ERichCurveInterpMode  PrevInterpMode  = Entry.bHasPreviousKey ? Entry.InterpMode  : RCIM_Cubic;

				const bool bWasAutoLikeOrLinear = !Entry.bHasPreviousKey
					|| PrevTangentMode == RCTM_Auto
					|| PrevTangentMode == RCTM_SmartAuto
					|| PrevTangentMode == RCTM_None
					|| PrevInterpMode  == RCIM_Linear;

				if (bWasAutoLikeOrLinear)
				{
					UE_LOGF(LogMovieScene, Warning,
						"Tangent compensation at frame %d: flipping rotation %ls axis from %ls/%ls to %ls/Cubic "
						"(other rotation channels at this frame are User/Break, so this axis's tangent is being baked).",
						Time.Value, AxisNames[Axis],
						TangentModeName(PrevTangentMode), InterpModeName(PrevInterpMode),
						TangentModeName(NewMode));
				}

				Value.TangentMode = NewMode;
				Value.InterpMode  = RCIM_Cubic;

				// Euler winding relative to the previous key (skip the first frame).
				if (FrameIdx > 0)
				{
					const TArrayView<const FFrameNumber> ChannelTimes = ChannelData.GetTimes();
					const int32 PredKeyIdx = Algo::LowerBound(ChannelTimes, Time) - 1;
					// Skip a predecessor only 1 tick away (start fresh there).
					if (ChannelTimes.IsValidIndex(PredKeyIdx) && (!bSkipOneTickPairs || (Time - ChannelTimes[PredKeyIdx]).Value > 1))
					{
						FMath::WindRelativeAnglesDegrees(Values[PredKeyIdx].Value, Value.Value);
					}
				}

				bWroteAnyAxis     = true;
			}

			bAnyCompensated = bAnyCompensated || bWroteAnyAxis;
		}

		return bAnyCompensated;
	}
}

template<typename ChannelType>
TPair<TOptional<FFrameNumber>, bool> IsActiveKeyAddedBeforeCurrentTime(
	const FFrameNumber& InCurrentTime,
	const FFrameNumber& InTime,
	const TArrayView<ChannelType*>& InChannels,
	TArray<FFrameNumber>& InOutFramesToCompensate)
{
	TPair< TOptional<FFrameNumber>, bool > Result;

	// this means that we're adding the constraint before the current frame
	if (InTime < InCurrentTime)
	{
		Result.Key = InCurrentTime;
		
		// add the current frame if missing
		const int32 Index = Algo::LowerBound(InOutFramesToCompensate, InCurrentTime);	
		if (Index >= InOutFramesToCompensate.Num() || InOutFramesToCompensate[Index] != InCurrentTime)
		{
			InOutFramesToCompensate.Insert(InCurrentTime, Index);
		}

		// check if there's a transform key before the current time
		// if that's not the case then we need to propagate the current offset
		const bool bPropagateRelative = [InChannels, InCurrentTime]()
		{
			for (const ChannelType* TransformChannel : InChannels)
			{
				const TArrayView<const FFrameNumber> FrameNumbers = TransformChannel->GetTimes();
				if (!FrameNumbers.IsEmpty())
				{
					if (FrameNumbers[0] < InCurrentTime)
					{
						return false;
					}
				}
			}
			return true;
		}();
		
		Result.Value = bPropagateRelative;
	}

	return Result;
}

