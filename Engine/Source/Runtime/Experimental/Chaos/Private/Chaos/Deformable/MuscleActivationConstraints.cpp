// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/Deformable/MuscleActivationConstraints.h"

#include "Chaos/PBDSoftsSolverParticles.h"
#include "Chaos/SoftsSolverParticlesRange.h"
#include "Chaos/XPBDCorotatedConstraints.h"

DEFINE_LOG_CATEGORY_STATIC(LogMuscleActivationConstraint, Log, All);

namespace Chaos::Softs
{

void FMuscleActivationTetrahedralConstraints::AddMuscles(const FSolverParticles& RestParticles, const Facade& FMuscleActivation, int32 VertexOffset, int32 ElementOffset)
{
	const int32 OldNum = OriginInsertionPair.Num();
	AddMuscles(FSolverParticlesRange(RestParticles, VertexOffset, static_cast<int32>(RestParticles.Size()) - VertexOffset), FMuscleActivation);
	// Apply VertexOffset and ElementOffset to the just-added entries to match the global-index contract of UpdateLengthBasedMuscleActivation(FSolverParticles).
	for (int32 i = OldNum; i < OriginInsertionPair.Num(); ++i)
	{
		OriginInsertionPair[i][0] += VertexOffset;
		OriginInsertionPair[i][1] += VertexOffset;
		for (int32 j = 0; j < MuscleActivationElement[i].Num(); ++j)
		{
			MuscleActivationElement[i][j] += ElementOffset;
		}
	}
}

void FMuscleActivationTetrahedralConstraints::AddMuscles(const FSolverParticlesRange& RestParticles, const Facade& FMuscleActivation)
{
	for (int MuscleIdx = 0; MuscleIdx < FMuscleActivation.NumMuscles(); MuscleIdx++)
	{
		Data MuscleActivationData = FMuscleActivation.GetMuscleActivationData(MuscleIdx);
		if (FMuscleActivation.IsValidGeometryIndex(MuscleActivationData.GeometryGroupIndex))
		{
			if (ensureMsgf(MuscleActivationData.MuscleLengthRatioThresholdForMaxActivation > 0 &&
				MuscleActivationData.MuscleLengthRatioThresholdForMaxActivation < 1,
				TEXT("MuscleLengthRatioThresholdForMaxActivation %f of muscle indexed %d is out of range (0,1), please check your setup."), MuscleActivationData.MuscleLengthRatioThresholdForMaxActivation, MuscleIdx)
				&&
				ensureMsgf(MuscleActivationData.MuscleActivationElement.Num() == MuscleActivationData.FiberDirectionMatrix.Num(),
					TEXT("MuscleActivationElement size %d is not equal to FiberDirectionMatrix size %d for muscle indexed %d"), MuscleActivationData.MuscleActivationElement.Num(), MuscleActivationData.FiberDirectionMatrix.Num(), MuscleIdx)
				&&
				ensureMsgf(MuscleActivationData.FiberLengthRatioAtMaxActivation > 0 &&
					MuscleActivationData.FiberLengthRatioAtMaxActivation < 1,
					TEXT("FiberLengthRatioAtMaxActivation %f of muscle indexed %d is out of range (0,1), please check your setup."), MuscleActivationData.FiberLengthRatioAtMaxActivation, MuscleIdx)
				&&
				ensureMsgf(MuscleActivationData.InflationVolumeScale > 0,
					TEXT("FiberLengthRatioAtMaxActivation %f of muscle indexed %d is <= 0, please check your setup."), MuscleActivationData.InflationVolumeScale, MuscleIdx))
			{
				if (!RestParticles.IsValidIndex(MuscleActivationData.OriginInsertionPair[0]) ||
					!RestParticles.IsValidIndex(MuscleActivationData.OriginInsertionPair[1]))
				{
					UE_LOGF(LogMuscleActivationConstraint, Error, "Muscle Idx[%d] has invalid origin[%d] or insertion[%d].",
						MuscleIdx, MuscleActivationData.OriginInsertionPair[0], MuscleActivationData.OriginInsertionPair[1]);
					continue;
				}
				const int32 OldSize = MuscleActivationElement.AddDefaulted(1);
				FiberDirectionMatrix.AddDefaulted(1);
				ContractionVolumeScale.AddDefaulted(1);
				for (int32 i = 0; i < MuscleActivationData.MuscleActivationElement.Num(); i++)
				{
					if (FMuscleActivation.IsValidElementIndex(MuscleActivationData.MuscleActivationElement[i]))
					{
						MuscleActivationElement[OldSize].Add(MuscleActivationData.MuscleActivationElement[i]);
						FiberDirectionMatrix[OldSize].Add(MuscleActivationData.FiberDirectionMatrix[i]);
						ContractionVolumeScale[OldSize].Add(MuscleActivationData.ContractionVolumeScale[i]);
					}
				}
				FiberLengthRatioAtMaxActivation.Add(MuscleActivationData.FiberLengthRatioAtMaxActivation);
				MuscleLengthRatioThresholdForMaxActivation.Add(MuscleActivationData.MuscleLengthRatioThresholdForMaxActivation);
				InflationVolumeScale.Add(MuscleActivationData.InflationVolumeScale);
				OriginInsertionPair.Add(MuscleActivationData.OriginInsertionPair);
				MuscleRestLength.Add((RestParticles.GetX(MuscleActivationData.OriginInsertionPair[0]) - RestParticles.GetX(MuscleActivationData.OriginInsertionPair[1])).Size());
				MuscleActivation.Add(FSolverReal(0));
				MuscleVertexOffset.Add(FMuscleActivation.MuscleVertexOffset(MuscleIdx));
				MuscleVertexCount.Add(FMuscleActivation.NumMuscleVertices(MuscleIdx));
				LengthActivationCurves.Add(FMuscleActivation.GetLengthActivationCurve(MuscleIdx));
			}
		}
		else
		{
			UE_LOGF(LogMuscleActivationConstraint, Error, "Muscle Idx[%d] has invalid geometry index[%d].",
				MuscleIdx, MuscleActivationData.GeometryGroupIndex);
		}
	}
}

void FMuscleActivationTetrahedralConstraints::UpdateLengthBasedMuscleActivation(const FSolverParticlesRange& InParticles)
{
	for (int32 MuscleIdx = 0; MuscleIdx < MuscleActivationElement.Num(); MuscleIdx++)
	{
		if (ensureMsgf(MuscleLengthRatioThresholdForMaxActivation[MuscleIdx] > 0 &&
			MuscleLengthRatioThresholdForMaxActivation[MuscleIdx] < 1,
			TEXT("MuscleLengthRatioThresholdForMaxActivation %f of muscle indexed %d is out of range (0,1), please check your setup."), MuscleLengthRatioThresholdForMaxActivation[MuscleIdx], MuscleIdx))
		{
			// calculate origin/insertion length
			const FSolverReal MuscleLengthRatio = (InParticles.P(OriginInsertionPair[MuscleIdx][0]) - InParticles.P(OriginInsertionPair[MuscleIdx][1])).Size() / MuscleRestLength[MuscleIdx];
			if (MuscleLengthRatio >= FSolverReal(1))
			{
				// not active
				MuscleActivation[MuscleIdx] = FSolverReal(0);
			}
			else
			{
				FSolverReal NormalizedMuscleLengthLevel = FMath::Clamp((FSolverReal(1) - MuscleLengthRatio) / (FSolverReal(1) - MuscleLengthRatioThresholdForMaxActivation[MuscleIdx]), FSolverReal(0), FSolverReal(1));
				if (LengthActivationCurves[MuscleIdx].GetNumKeys())
				{
					MuscleActivation[MuscleIdx] = LengthActivationCurves[MuscleIdx].Eval(NormalizedMuscleLengthLevel);
				}
				else
				{
					// no keys, default to linear muscle activation model: muscle reaches max activation 1 at threshold length
					MuscleActivation[MuscleIdx] = NormalizedMuscleLengthLevel;
				}
			}
		}
	}
}

void FMuscleActivationTetrahedralConstraints::UpdateLengthBasedMuscleActivation(const FSolverParticles& InParticles)
{
	UpdateLengthBasedMuscleActivation(FSolverParticlesRange(InParticles));
}

void FMuscleActivationTetrahedralConstraints::ApplyMuscleActivation(FXPBDCorotatedTetrahedralConstraints& Constraints) const
{
	for (int32 MuscleIdx = 0; MuscleIdx < MuscleActivationElement.Num(); MuscleIdx++)
	{
		if (ensureMsgf(MuscleActivationElement[MuscleIdx].Num() == FiberDirectionMatrix[MuscleIdx].Num(),
			TEXT("MuscleActivationElement[%d].Num() = %d, not equal to FiberDirectionMatrix[%d].Num() = %d"), MuscleIdx, MuscleActivationElement[MuscleIdx].Num(), MuscleIdx, FiberDirectionMatrix[MuscleIdx].Num())
			&& ensureMsgf(FiberLengthRatioAtMaxActivation[MuscleIdx] > 0 &&
				FiberLengthRatioAtMaxActivation[MuscleIdx] < 1,
				TEXT("FiberLengthRatioAtMaxActivation %f of muscle indexed %d is out of range (0,1), please check your setup."), FiberLengthRatioAtMaxActivation[MuscleIdx], MuscleIdx))
		{
			const FSolverReal FiberLengthRatio = FSolverReal(1) - MuscleActivation[MuscleIdx] * (FSolverReal(1) - FiberLengthRatioAtMaxActivation[MuscleIdx]);
			for (int32 ElemIdx = 0; ElemIdx < MuscleActivationElement[MuscleIdx].Num(); ElemIdx++)
			{
				Constraints.ModifyDmInverseFromMuscleLength(MuscleActivationElement[MuscleIdx][ElemIdx], FiberLengthRatio, FiberDirectionMatrix[MuscleIdx][ElemIdx], ContractionVolumeScale[MuscleIdx][ElemIdx]);
			}
		}
	}
}

void FMuscleActivationTetrahedralConstraints::ApplyInflationVolumeScale(FXPBDCorotatedTetrahedralConstraints& Constraints) const
{
	for (int32 MuscleIdx = 0; MuscleIdx < MuscleActivationElement.Num(); MuscleIdx++)
	{
		if (ensureMsgf(MuscleActivationElement[MuscleIdx].Num() == FiberDirectionMatrix[MuscleIdx].Num(),
			TEXT("MuscleActivationElement[%d].Num() = %d, not equal to FiberDirectionMatrix[%d].Num() = %d"), MuscleIdx, MuscleActivationElement[MuscleIdx].Num(), MuscleIdx, FiberDirectionMatrix[MuscleIdx].Num())
			&& ensureMsgf(InflationVolumeScale[MuscleIdx] > 0,
				TEXT("InflationVolumeScale %f of muscle indexed %d is <= 0, please check your setup."), InflationVolumeScale[MuscleIdx], MuscleIdx))
		{
			for (int32 ElemIdx = 0; ElemIdx < MuscleActivationElement[MuscleIdx].Num(); ElemIdx++)
			{
				Constraints.ModifyDmInverseSaveFromInflationVolumeScale(MuscleActivationElement[MuscleIdx][ElemIdx], InflationVolumeScale[MuscleIdx], FiberDirectionMatrix[MuscleIdx][ElemIdx]);
			}
		}
	}
}

}// End namespace Chaos::Softs
