// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperProcessor.h"
#include "RigMapperLog.h"
#include "RigMapperDefinition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigMapperProcessor)

DEFINE_STAT(STAT_RigMapperGetRigMapper);
DEFINE_STAT(STAT_RigMapperLoadDefinition);


FRigMapperDefinitionsSingleton& FRigMapperDefinitionsSingleton::Get()
{
	static FRigMapperDefinitionsSingleton SingletonInstance;
	return SingletonInstance;
}

void FRigMapperDefinitionsSingleton::ClearFromCache(const TObjectPtr<const URigMapperDefinition>& InDefinition)
{
	// remove the rig mapper from the cache if it exists
	RigMappers.Remove(InDefinition);
	if (InDefinition)
	{
		++InDefinition->CacheRevision;
		// The next compile can come from other content, so validating again must advance the revision too.
		InDefinition->ValidatedContentHash.Reset();
		InDefinition->CompiledContentHash.Reset();
	}
}

bool FRigMapperDefinitionsSingleton::GetRigMapper(const TObjectPtr<const URigMapperDefinition>& InDefinition, FacialRigMapping::FRigMapper& OutRigMapper)
{
	SCOPE_CYCLE_COUNTER(STAT_RigMapperGetRigMapper);
	OutRigMapper.Reset();
	FSoftObjectPath DefinitionSoftObjectPath(InDefinition);
	if (const FacialRigMapping::FRigMapper* RigMapper = RigMappers.Find(DefinitionSoftObjectPath); RigMapper != nullptr)
	{
		OutRigMapper = *RigMapper;
	}
	else
	{
		SCOPE_CYCLE_COUNTER(STAT_RigMapperLoadDefinition);
		if (!OutRigMapper.LoadDefinition(InDefinition))
		{
			UE_LOGF(LogRigMapper, Error, "Could not load definition (%ls)", *InDefinition->GetPathName())
			return false;
		}
		// This compiles the content as it is now, which can differ from what was last validated after a direct edit, so
		// the next Validate must clear the cache unless it validates this content. Hashed in the editor only, where
		// definitions are edited; elsewhere the next Validate always clears.
#if WITH_EDITOR
		InDefinition->CompiledContentHash = InDefinition->ComputeContentHash();
#else
		InDefinition->ValidatedContentHash.Reset();
#endif
		if (!InDefinition->WasDefinitionValidated())
		{
			UE_LOGF(LogRigMapper, Warning, "RigMapper definition asset (%ls) was not validated please ensure that all RigMapper node definitions have been set to validated assets.", *InDefinition->GetPathName())
		}
		RigMappers.Add(DefinitionSoftObjectPath, OutRigMapper);
	}
	return true;
}

FRigMapperProcessor::FRigMapperProcessor(const TArray<URigMapperDefinition*>& InDefinitions)
{
	for (const URigMapperDefinition* Definition : InDefinitions)
	{
		if (Definition)
		{
			FacialRigMapping::FRigMapper RigMapper;
			if (!FRigMapperDefinitionsSingleton::Get().GetRigMapper(Definition, RigMapper))

			{
				UE_LOGF(LogRigMapper, Error, "Could not load definition %ls", *Definition->GetPathName())
					RigMappers.Empty();
				return;
			}
			RigMappers.Add(MoveTemp(RigMapper));
		}
	}

	IndexCache.AddDefaulted(RigMappers.Num());
	CachedCurveNames.AddDefaulted(RigMappers.Num());
}

FRigMapperProcessor::FRigMapperProcessor(URigMapperDefinition* InDefinition)
{
	if (InDefinition)
	{
		FacialRigMapping::FRigMapper RigMapper;
		if (!FRigMapperDefinitionsSingleton::Get().GetRigMapper(InDefinition, RigMapper))

		{
			UE_LOGF(LogRigMapper, Error, "Could not load definition %ls", *InDefinition->GetPathName())
				RigMappers.Empty();
			return;
		}
		RigMappers.Add(MoveTemp(RigMapper));
		IndexCache.AddDefaulted(RigMappers.Num());
		CachedCurveNames.AddDefaulted(RigMappers.Num());
	}
}

bool FRigMapperProcessor::IsValid() const
{
	if (RigMappers.IsEmpty())
	{
		return false;
	}
	return true;
}

const TArray<FName>& FRigMapperProcessor::GetInputNames() const
{
	return RigMappers[0].GetInputNames();
}

const TArray<FName>& FRigMapperProcessor::GetOutputNames() const
{
	return RigMappers.Last().GetOutputNames();
}

bool FRigMapperProcessor::EvaluateFrames(const TArray<FName>& CurveNames, const TArray<FPoseValues>& InFrameValues, TArray<FPoseValues>& OutFrameValues)
{
	if (!IsValid())
	{
		return false;
	}
	bool bValid = true;

	/**
	 * Allocated ONCE, outside the rig loop. Resetting per rig mapper wiped every intermediate result the
	 * moment a second definition was chained: pass 1 wrote its outputs into OutFrameValues, pass 2 cleared
	 * them and then fed the now-empty array back in as its own input, which EvaluateFrame_Internal rejects
	 * on the name/value count check. Chained batch evaluation therefore produced empty output for every
	 * frame and reported failure.
	 */
	OutFrameValues.Reset(InFrameValues.Num());
	OutFrameValues.AddDefaulted(InFrameValues.Num());

	for (int32 RigIndex = 0; RigIndex < RigMappers.Num(); RigIndex++)
	{
		for (int32 FrameIndex = 0; FrameIndex < InFrameValues.Num(); FrameIndex++)
		{
			if (RigIndex == 0)
			{
				bValid &= EvaluateFrame_Internal(CurveNames, InFrameValues[FrameIndex], OutFrameValues[FrameIndex], RigIndex);
			}
			else
			{
				bValid &= EvaluateFrame_Internal(RigMappers[RigIndex - 1].GetOutputNames(), OutFrameValues[FrameIndex], OutFrameValues[FrameIndex], RigIndex);
			}
		}
	}
	return bValid;
}

bool FRigMapperProcessor::EvaluateFrames(const TArray<FName>& CurveNames, const TArray<FPoseValues>& InFrameValues, TArray<FName>& OutCurveNames,
	TArray<FPoseValues>& OutFrameValues)
{
	if (!IsValid() || !EvaluateFrames(CurveNames, InFrameValues, OutFrameValues))
	{
		return false;
	}
	const TArray<FName>& NewOutputNames = RigMappers.Last().GetOutputNames();
	OutCurveNames.Reset(NewOutputNames.Num());
	OutCurveNames.Append(NewOutputNames);
	return true;
}

bool FRigMapperProcessor::EvaluateFrames_Interp(const TArray<FName>& CurveNames, const TArray<FPoseValues>& InFrameValues, TArray<FPoseValues>& OutFrameValues, const TArray<FFrameTime>& FrameTimes)
{
	if (!IsValid())
	{
		return false;
	}
	if (FrameTimes.Num() != InFrameValues.Num())
	{
		UE_LOGF(LogRigMapper, Warning, "Cannot interpolate frames: %d frame times were given for %d frames", FrameTimes.Num(), InFrameValues.Num())
		return false;
	}
	for (int32 FrameIndex = 0; FrameIndex < InFrameValues.Num(); ++FrameIndex)
	{
		if (InFrameValues[FrameIndex].Num() != CurveNames.Num())
		{
			UE_LOGF(LogRigMapper, Warning, "Cannot interpolate frames: frame %d has %d values for %d curves",
				FrameIndex, InFrameValues[FrameIndex].Num(), CurveNames.Num())
			return false;
		}
	}

	// Frames may be given in any order; gaps are filled along time, while the output keeps the input order.
	// Frames at the same time keep their input order, so where a curve is keyed twice at one time, the later key wins.
	TArray<int32> FrameOrder;
	FrameOrder.Reserve(InFrameValues.Num());
	for (int32 FrameIndex = 0; FrameIndex < InFrameValues.Num(); ++FrameIndex)
	{
		FrameOrder.Add(FrameIndex);
	}
	FrameOrder.StableSort([&FrameTimes](const int32 Lhs, const int32 Rhs)
	{
		return FrameTimes[Lhs] < FrameTimes[Rhs];
	});

	// The difference of two frame times in frames. Computed from the frame numbers in 64 bits and the subframes separately:
	// converting each time to a double first loses subframes at large frame numbers, and subtracting FFrameTimes narrows
	// the frame number difference to 32 bits, which overflows for times that are far apart.
	const auto GetTimeDifference = [](const FFrameTime& Later, const FFrameTime& Earlier)
	{
		const int64 FrameDifference = static_cast<int64>(Later.FrameNumber.Value) - static_cast<int64>(Earlier.FrameNumber.Value);
		return static_cast<double>(FrameDifference) + (static_cast<double>(Later.GetSubFrame()) - static_cast<double>(Earlier.GetSubFrame()));
	};

	// Matches the editor's sparse key baking: an unset value between two keys of its curve is interpolated by time,
	// one before the first key or after the last holds that key, and a curve with no key stays unset.
	TArray<FPoseValues> FilledFrameValues = InFrameValues;
	for (int32 CurveIndex = 0; CurveIndex < CurveNames.Num(); ++CurveIndex)
	{
		int32 PreviousKeyOrder = INDEX_NONE;
		for (int32 KeyOrder = 0; KeyOrder < FrameOrder.Num(); ++KeyOrder)
		{
			const TOptional<float>& Key = InFrameValues[FrameOrder[KeyOrder]][CurveIndex];
			if (!Key.IsSet())
			{
				continue;
			}
			const int32 FirstGapOrder = PreviousKeyOrder == INDEX_NONE ? 0 : PreviousKeyOrder + 1;
			for (int32 GapOrder = FirstGapOrder; GapOrder < KeyOrder; ++GapOrder)
			{
				float GapValue = Key.GetValue();
				if (PreviousKeyOrder != INDEX_NONE)
				{
					const float PreviousValue = InFrameValues[FrameOrder[PreviousKeyOrder]][CurveIndex].GetValue();
					const FFrameTime& PreviousTime = FrameTimes[FrameOrder[PreviousKeyOrder]];
					const double Span = GetTimeDifference(FrameTimes[FrameOrder[KeyOrder]], PreviousTime);
					GapValue = PreviousValue;
					if (Span > 0.0)
					{
						const double Alpha = GetTimeDifference(FrameTimes[FrameOrder[GapOrder]], PreviousTime) / Span;
						GapValue = static_cast<float>(FMath::Lerp(static_cast<double>(PreviousValue), static_cast<double>(Key.GetValue()), Alpha));
					}
				}
				FilledFrameValues[FrameOrder[GapOrder]][CurveIndex] = GapValue;
			}
			PreviousKeyOrder = KeyOrder;
		}
		if (PreviousKeyOrder != INDEX_NONE)
		{
			const float LastValue = InFrameValues[FrameOrder[PreviousKeyOrder]][CurveIndex].GetValue();
			for (int32 GapOrder = PreviousKeyOrder + 1; GapOrder < FrameOrder.Num(); ++GapOrder)
			{
				FilledFrameValues[FrameOrder[GapOrder]][CurveIndex] = LastValue;
			}
		}
	}

	return EvaluateFrames(CurveNames, FilledFrameValues, OutFrameValues);
}

bool FRigMapperProcessor::EvaluateFrame(const TArray<FName>& CurveNames, const FPoseValues& InCurveValues, FPoseValues& OutCurveValues)
{
	if (!IsValid())
	{
		return false;
	}
	bool bValid = true;
	
	for (int32 RigIndex = 0; RigIndex < RigMappers.Num(); RigIndex++)
	{
		if (RigIndex == 0)
		{
			bValid &= EvaluateFrame_Internal(CurveNames, InCurveValues, OutCurveValues, RigIndex);
		}
		else
		{
			bValid &= EvaluateFrame_Internal(RigMappers[RigIndex - 1].GetOutputNames(), OutCurveValues, OutCurveValues, RigIndex);
		}
	}

	// Report what actually happened. This previously returned true unconditionally, so a mismatched
	// name/value count or an invalid rig mapper was indistinguishable from success and surfaced only as
	// silently unset outputs downstream.
	return bValid;
}

bool FRigMapperProcessor::EvaluateFrame(const TArray<FName>& CurveNames, const FPoseValues& InCurveValues, TArray<FName>& OutCurveNames,
	FPoseValues& OutCurveValues)
{
	if (!IsValid() || !EvaluateFrame(CurveNames, InCurveValues, OutCurveValues))
	{
		return false;
	}
	const TArray<FName>& NewOutputNames = RigMappers.Last().GetOutputNames();
	OutCurveNames.Reset(NewOutputNames.Num());
	OutCurveNames.Append(NewOutputNames);
	return true;
}


bool FRigMapperProcessor::EvaluateFrame_Internal(const TArray<FName>& CurveNames, const FPoseValues& InCurveValues, FPoseValues& OutCurveValues, const int32 RigIndex)
{
	if (!RigMappers.IsValidIndex(RigIndex) || !RigMappers[RigIndex].IsValid() || CurveNames.Num() != InCurveValues.Num())
	{
		return false;
	}

	const TArray<FName>& InputNames = RigMappers[RigIndex].GetInputNames();

	/**
	 * Rebuild the index cache whenever the curve names differ from the ones it was built from.
	 *
	 * Comparing CONTENTS rather than count is the whole point: the previous check compared the cache's
	 * Max() - its allocated capacity, not even its element count - against the number of curve names, so a
	 * different set of names with the same count silently reused the previous call's indices and mapped
	 * values onto the wrong inputs. The full comparison costs one linear pass on the cache-hit path, which
	 * is cheap next to the per-name Find it avoids.
	 */
	if (CachedCurveNames[RigIndex] != CurveNames)
	{
		CachedCurveNames[RigIndex] = CurveNames;

		IndexCache[RigIndex].Reset(CurveNames.Num());
		for (const FName& CurveName : CurveNames)
		{
			// INDEX_NONE for a curve this rig mapper has no input for; the set loop below skips those.
			IndexCache[RigIndex].Add(InputNames.Find(CurveName));
		}
	}

	RigMappers[RigIndex].SetDirty();

	// Set inputs
	for (int32 CurveIndex = 0; CurveIndex < CurveNames.Num(); CurveIndex++)
	{
		const int32 InputIndex = IndexCache[RigIndex][CurveIndex];
		if (InputNames.IsValidIndex(InputIndex) && InCurveValues[CurveIndex].IsSet())
		{
			RigMappers[RigIndex].SetDirectValue(InputIndex, InCurveValues[CurveIndex].GetValue());
		}
	}
	
	RigMappers[RigIndex].GetOptionalFloatOutputValuesInOrder(OutCurveValues);
	return true;
}
