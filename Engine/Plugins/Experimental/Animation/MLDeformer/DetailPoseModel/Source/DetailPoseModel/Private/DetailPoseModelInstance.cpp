// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailPoseModelInstance.h"
#include "DetailPoseModel.h"
#include "DetailPoseModelVizSettings.h"
#include "DetailPoseModelInputInfo.h"
#include "NeuralMorphNetwork.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/ExternalMorphSet.h"
#include "Algo/MinElement.h"

#if INTEL_ISPC
	#include "DetailPoseModelPoseSearch.ispc.generated.h"
#endif

CSV_DECLARE_CATEGORY_MODULE_EXTERN(MLDEFORMERFRAMEWORK_API, MLDeformer);

namespace 
{
	float CalculateDetailPoseDistance(const TConstArrayView<float> ValuesA, const TConstArrayView<float> ValuesB)
	{
		check(ValuesA.Num() == ValuesB.Num());

		#if INTEL_ISPC
			return ispc::CalcDistance(ValuesA.GetData(), ValuesB.GetData(), ValuesA.Num());
		#else
			float Distance = 0.0f;
			const int32 NumValues = ValuesA.Num();
			for (int32 Index = 0; Index < NumValues; ++Index)
			{
				const float Diff = ValuesA[Index] - ValuesB[Index];
				Distance += Diff * Diff;
			}

			return Distance;
		#endif
	}

	bool CalculateDetailPoseDistances(const UDetailPoseModel& DetailPoseModel, const TConstArrayView<float> CurrentPoseValues, TArray<float>& OutDetailPoseDistances)
	{
		const TArray<FDetailPoseModelDetailPose>& DetailPoses = DetailPoseModel.GetDetailPoses();
		for (int32 DetailPoseIndex = 0; DetailPoseIndex < DetailPoses.Num(); ++DetailPoseIndex)
		{
			const TConstArrayView<float> DetailPoseValues(DetailPoses[DetailPoseIndex].PoseValues);
			if (DetailPoseValues.Num() != CurrentPoseValues.Num())
			{
				return false;
			}
			OutDetailPoseDistances[DetailPoseIndex] = CalculateDetailPoseDistance(DetailPoseValues, CurrentPoseValues);
		}
		return true;
	}

	void UpdateWeight(float& OutWeight, float& InOutPrevWeight, float TargetWeight, float BlendSpeed)
	{
		const float BlendedWeight = BlendSpeed * TargetWeight + (1.0f - BlendSpeed) * InOutPrevWeight;
		OutWeight = BlendedWeight;
		InOutPrevWeight = BlendedWeight;
	}

	void UpdateRBFWeights(TArrayView<float> OutMorphWeights, TArrayView<float> SquaredDistances, TArrayView<float> InOutPrevWeights, float Sigma, float DetailPoseWeight, float BlendSpeed)
	{
		// NOTE: this method modifies the squared distances as well.

		const int32 NumDetailPoses = OutMorphWeights.Num();
		check(InOutPrevWeights.Num() == NumDetailPoses);
		check(SquaredDistances.Num() == NumDetailPoses);
		check(NumDetailPoses > 0);

		const float MinD2 = *Algo::MinElement(SquaredDistances);
		float SumWeights = 0.0f;
		const float Sigma2 = FMath::Max(Sigma * Sigma, 1e-6f);
		for (int32 Index = 0; Index < NumDetailPoses; ++Index)
		{
			float Weight = (SquaredDistances[Index] - MinD2) / Sigma2;
			constexpr float CutOff = 3.0f;
			if (Weight < CutOff)
			{
				Weight = FMath::Exp(-Weight);
				SquaredDistances[Index] = Weight;
				SumWeights += Weight;
			}
			else
			{
				SquaredDistances[Index] = 0.0f;
			}
		}

		SumWeights = FMath::Max(SumWeights, 1e-6f);
		for (int32 Index = 0; Index < NumDetailPoses; ++Index)
		{
			const float W = SquaredDistances[Index] / SumWeights * DetailPoseWeight;
			UpdateWeight(OutMorphWeights[Index], InOutPrevWeights[Index], W, BlendSpeed);
		}
	}

	void UpdateWeights(TArrayView<float> OutDetailPoseWeights, TConstArrayView<float> DistancePerDetailPose, TArrayView<float> InOutPrevDetailPoseWeights, float BlendSpeed, float ModelWeight)
	{
		// Find the detail pose index that has the smallest distance (to the current pose).
		const float* MinDistancePtr = Algo::MinElement(DistancePerDetailPose);
		const int32 MinDistanceDetailPoseIndex = MinDistancePtr - DistancePerDetailPose.GetData();

		for (int32 DetailPoseIndex = 0; DetailPoseIndex < OutDetailPoseWeights.Num(); ++DetailPoseIndex)
		{
			const float TargetWeight = (MinDistanceDetailPoseIndex == DetailPoseIndex) ? ModelWeight : 0.0f;
			UpdateWeight(OutDetailPoseWeights[DetailPoseIndex], InOutPrevDetailPoseWeights[DetailPoseIndex], TargetWeight, BlendSpeed); 
		}
	}

	void UpdateDetailPoseWeights(const UDetailPoseModel* DetailPoseModel, TArrayView<float> OutDetailPoseWeights, TArrayView<float> DistancePerDetailPose, TArrayView<float> InOutPrevDetailPoseWeights, float BlendSpeed, float ModelWeight)
	{
		#if WITH_EDITOR
			const UDetailPoseModelVizSettings* CastVizSettings = Cast<UDetailPoseModelVizSettings>(DetailPoseModel->GetVizSettings());
			const float DetailPoseWeight = CastVizSettings ? CastVizSettings->GetDetailPoseWeight() : 1.0f;
		#else
			const float DetailPoseWeight = 1.0f;
		#endif

		if (DetailPoseModel->GetUseRBFBlending())
		{
			UpdateRBFWeights(OutDetailPoseWeights, DistancePerDetailPose, InOutPrevDetailPoseWeights, DetailPoseModel->GetRBFRange(), ModelWeight * DetailPoseWeight, BlendSpeed);
		}
		else
		{
			UpdateWeights(OutDetailPoseWeights, DistancePerDetailPose, InOutPrevDetailPoseWeights, BlendSpeed, ModelWeight * DetailPoseWeight);
		}
	}
}	// Anonymous namespace


void UDetailPoseModelInstance::Init(USkeletalMeshComponent* SkelMeshComponent)
{
	Super::Init(SkelMeshComponent);

	UDetailPoseModel* DetailPoseModel = Cast<UDetailPoseModel>(Model);
	const int32 NumDetailPoses = DetailPoseModel ? DetailPoseModel->GetDetailPoses().Num() : 0;
	BestDetailPoseIndex = INDEX_NONE;

	DetailPoseDistances.Reset();
	DetailPoseDistances.SetNumZeroed(NumDetailPoses);

	DetailPosePrevWeights.Reset();
	DetailPosePrevWeights.SetNumZeroed(NumDetailPoses);
}

void UDetailPoseModelInstance::Execute(float ModelWeight)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UDetailPoseModelInstance::Execute)
	CSV_SCOPED_TIMING_STAT(MLDeformer, DetailPoseModelInstanceExecute);
	BestDetailPoseIndex = INDEX_NONE;
	if (!SkeletalMeshComponent)
	{
		return;
	}

	// This can fail when applying the deformer to an incompatible skeletal mesh component.
	const int32 LOD = SkeletalMeshComponent->GetPredictedLODLevel();
	FExternalMorphSetWeights* WeightData = FindWeightData(LOD);
	if (!WeightData)
	{
		return;
	}
	const auto ResetWeights = [this, WeightData]()
	{
		WeightData->ZeroWeights();
		FMemory::Memzero(DetailPosePrevWeights.GetData(), DetailPosePrevWeights.Num() * sizeof(float));
	};
	UDetailPoseModel* DetailPoseModel = Cast<UDetailPoseModel>(Model);
	if (!DetailPoseModel)
	{
		ResetWeights();
		return;
	}
	const UDetailPoseModelInputInfo* InputInfo = Cast<UDetailPoseModelInputInfo>(DetailPoseModel->GetInputInfo());
	const UNeuralMorphNetwork* Network = DetailPoseModel->GetNeuralMorphNetwork();
	if (!InputInfo || !Network || Network->IsEmpty() || !NetworkInstance || NetworkInstance->GetOuter() != Network ||
		Network->GetMode() != ENeuralMorphMode::Global || InputInfo->GetNumGlobalMorphTargets() != Network->GetNumMainOutputs() ||
		NetworkInstance->GetOutputs().Num() != Network->GetNumOutputs() || NetworkInstance->GetInputs().Num() != Network->GetNumInputs())
	{
		ResetWeights();
		return;
	}
	const int32 NumDetailPoses = DetailPoseModel->GetDetailPoses().Num();
	if (int64(WeightData->Weights.Num()) != int64(Network->GetNumMainOutputs()) + 1 + NumDetailPoses)
	{
		ResetWeights();
		return;
	}
	if (DetailPoseDistances.Num() != NumDetailPoses || DetailPosePrevWeights.Num() != NumDetailPoses)
	{
		DetailPoseDistances.SetNumUninitialized(NumDetailPoses);
		DetailPosePrevWeights.Reset();
		DetailPosePrevWeights.SetNumZeroed(NumDetailPoses);
	}
	const TConstArrayView<float> CurrentPoseValues = NetworkInstance->GetInputs();
	if (!CalculateDetailPoseDistances(*DetailPoseModel, CurrentPoseValues, DetailPoseDistances))
	{
		ResetWeights();
		return;
	}

	Super::Execute(ModelWeight);
	if (NumDetailPoses > 0)
	{
		#if WITH_EDITOR
			const float* MinDistancePtr = Algo::MinElement(DetailPoseDistances);
			if (MinDistancePtr)
			{
				BestDetailPoseIndex = static_cast<int32>(MinDistancePtr - DetailPoseDistances.GetData());
			}
		#endif
		const float BlendSpeed = DetailPoseModel->GetBlendSpeed();
		TArrayView<float> DetailPoseWeights(WeightData->Weights.GetData() + Network->GetNumMainOutputs() + 1, NumDetailPoses);
		UpdateDetailPoseWeights(DetailPoseModel, DetailPoseWeights, DetailPoseDistances, DetailPosePrevWeights, BlendSpeed, ModelWeight);
	}
}
