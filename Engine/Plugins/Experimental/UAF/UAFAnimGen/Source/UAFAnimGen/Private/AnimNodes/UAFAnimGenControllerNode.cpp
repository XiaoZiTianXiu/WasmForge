// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNodes/UAFAnimGenControllerNode.h"
#include "UAF/Notify/UAFNotifyInjectionUtils.h"
#include "UAF/Notify/UAFSpawnModifierNotifyState.h"

#include "AnimGenAutoEncoder.h"

#include "AnimDatabaseMath.h"
#include "AnimDatabasePose.h"

#include "LearningRandom.h"
#include "LearningNeuralNetwork.h"

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFAnimGenControllerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFAnimGenControllerNode>(Context, *this);
	}

	void FUAFAnimGenControllerNode::PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode)
	{
		// The outputs name classes, so the class default holds the tag.
		const FUAFAnimGenControllerNode* This = static_cast<const FUAFAnimGenControllerNode*>(InOutNode.GetReference());
		const bool bHasUntaggedSpawnState = This->Desc.AnimNotifyStateOutputs.ContainsByPredicate([](const FUAFAnimDatabasePoseAnimNotifyStateOutput& Output)
			{
				const UClass* StateClass = Output.AnimNotifyState.Get();
				return StateClass != nullptr && StateClass->IsChildOf<UUAFSpawnModifierNotifyState>()
					&& !GetDefault<UUAFSpawnModifierNotifyState>(StateClass)->SiteTag.IsValid();
			});

		if (bHasUntaggedSpawnState)
		{
			Notify::WrapWithImplicitInjectionSite(Context, InOutNode);
		}
	}

	FUAFAnimGenControllerNode::FUAFAnimGenControllerNode(FUAFAnimGraphUpdateContext& Context, const FUAFAnimGenControllerNodeDesc& InDesc)
		: FUAFAnimNode(Context)
		, Desc(InDesc)
	{
		InitializeAs<FUAFAnimGenControllerNode>(Context);

		CurrPoseData = MakeShared<UE::AnimDatabase::FPoseData>();
		PrevPoseData = MakeShared<UE::AnimDatabase::FPoseData>();

		LoadPoseOp.SetPoseData(nullptr, {}, {});
		LoadPoseOp.SetDebugOwner(this);

		RandomState = InDesc.Seed;

		SetPostAnimOp(&LoadPoseOp);

		// Setup Controller

		if (!Desc.Controller || !Desc.Controller->IsValid()) { bControllerValid = false; return; }

		// Get Control Schema and allocate control vectors

		const FAnimGenControlSchema& ControlSchema = Desc.Controller->ControlSchema;
		const FAnimGenControlSchemaElement& ControlSchemaElement = Desc.Controller->ControlSchemaElement;
		check(ControlSchema.ObservationSchema.IsValid() && ControlSchema.ObservationSchema->Schema.IsValid(ControlSchemaElement.SchemaElement));

		ControlVectorSize = ControlSchema.ObservationSchema->Schema.GetObservationVectorSize(ControlSchemaElement.SchemaElement);
		EncodedControlVectorSize = ControlSchema.ObservationSchema->Schema.GetEncodedVectorSize(ControlSchemaElement.SchemaElement);
		ControlDistributionVectorSize = ControlSchema.ObservationSchema->Schema.GetObservationDistributionVectorSize(ControlSchemaElement.SchemaElement);

		ControlVector.SetNumUninitialized({ 1, ControlVectorSize });
		EncodedControlVector.SetNumUninitialized({ 1, EncodedControlVectorSize });
		UE::Learning::Array::Zero(ControlVector);
		UE::Learning::Array::Zero(EncodedControlVector);

		// Get Networks and create inference

		check(Desc.Controller->ControlEncoderNetwork);
		check(Desc.Controller->LOD0Network);
		check(Desc.Controller->LOD1Network);
		check(Desc.Controller->LOD2Network);

		ControlEncoderInference = Desc.Controller->ControlEncoderNetwork->GetNetwork()->CreateInferenceObject(1);
		LOD0Inference = Desc.Controller->LOD0Network->GetNetwork()->CreateInferenceObject(1);
		LOD1Inference = Desc.Controller->LOD1Network->GetNetwork()->CreateInferenceObject(1);
		LOD2Inference = Desc.Controller->LOD2Network->GetNetwork()->CreateInferenceObject(1);

		check(Desc.Controller->AutoEncoder);
		EncoderInference = Desc.Controller->AutoEncoder->EncoderNetwork->GetNetwork()->CreateInferenceObject(1);
		DecoderInference = Desc.Controller->AutoEncoder->DecoderNetwork->GetNetwork()->CreateInferenceObject(1);

		// Reset Pose State

		const int32 RequiredBoneNum = Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices.Num();

		PrevPoseData->Resize(1, RequiredBoneNum, Desc.Controller->AutoEncoder->GetAttributeTypes(), Desc.Controller->AutoEncoder->GetAttributeNames());
		CurrPoseData->Resize(1, RequiredBoneNum, Desc.Controller->AutoEncoder->GetAttributeTypes(), Desc.Controller->AutoEncoder->GetAttributeNames());
		OutputPoseData.Resize(1, RequiredBoneNum, Desc.Controller->AutoEncoder->GetAttributeTypes(), Desc.Controller->AutoEncoder->GetAttributeNames());

		Desc.Controller->AutoEncoder->SetDefaultPoseData(PrevPoseData->View(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);
		Desc.Controller->AutoEncoder->SetDefaultPoseData(CurrPoseData->View(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);
		Desc.Controller->AutoEncoder->SetDefaultPoseData(OutputPoseData.View(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);

		LoadPoseOp.SetPoseData(CurrPoseData, Desc.Controller->AutoEncoder->GetBoneNames(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);
		LoadPoseOp.SetPrevPoseData(PrevPoseData);

		// Setup Additional Outputs

		LoadPoseOp.SetCurveOutputs(Desc.CurveOutputs);
		LoadPoseOp.SetAttributeOutputs(Desc.AttributeOutputs);
		LoadPoseOp.SetAnimNotifyOutputs(Desc.AnimNotifyOutputs, Desc.AnimNotifyStateOutputs);

		// Allocate Pose Vector

		PoseVectorSize = Desc.Controller->AutoEncoder->GetPoseVectorSize();
		EncodedPoseVectorSize = Desc.Controller->AutoEncoder->GetEncodingSize();

		PoseVector.SetNumUninitialized({ 1, PoseVectorSize });
		UnnormalizedEncodedPoseVector.SetNumUninitialized({ 1, EncodedPoseVectorSize });
		EncodedPoseVector.SetNumUninitialized({ 1, EncodedPoseVectorSize });
		EncodedPoseVectorBlock.SetNumUninitialized({ 4, EncodedPoseVectorSize });
		DenoiserInputVector.SetNumUninitialized({ 1, EncodedPoseVectorSize * 5 + EncodedControlVectorSize });
		UE::Learning::Array::Zero(PoseVector);
		UE::Learning::Array::Zero(UnnormalizedEncodedPoseVector);
		UE::Learning::Array::Zero(EncodedPoseVector);
		UE::Learning::Array::Zero(EncodedPoseVectorBlock);
		UE::Learning::Array::Zero(DenoiserInputVector);

		// Pose Needs Reset

		bControllerValid = true;
		bPoseStateRequiresReset = true;
	}

	void FUAFAnimGenControllerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_AnimGenController_Update, FColor::Orange);

		// Capture the weight and blending out state used to filter the notifies we output

		LoadPoseOp.SetCapturedNotifyState(Context.GetTotalWeight(), Context.IsBlendingOut());

		if (!Desc.Controller || !Desc.Controller->IsValid() || !bControllerValid) { return; }

		// Check Input Controls are Valid

		const FAnimGenControlSchema& ControlSchema = Desc.Controller->ControlSchema;
		const FAnimGenControlSchemaElement& ControlSchemaElement = Desc.Controller->ControlSchemaElement;
		check(ControlSchema.IsValid() && ControlSchema.IsElementValid(ControlSchemaElement));

		FAnimGenControlObject ControlObject;
		Desc.ControlObject.GetValue<FAnimGenControlObject>(Context.GetVariablesOwner(), ControlObject);

		FAnimGenControlObjectElement ControlObjectElement;
		Desc.ControlObjectElement.GetValue<FAnimGenControlObjectElement>(Context.GetVariablesOwner(), ControlObjectElement);

		if (!UAnimGenControls::ValidateControlObjectMatchesSchema(
			ControlSchema,
			ControlSchemaElement,
			ControlObject,
			ControlObjectElement))
		{
			if (ControlObject.IsValid())
			{
				UE::AnimGen::FSpinLockScope ObjectLock(ControlObject.ObservationObject->Lock);

				ControlObject.ObservationObject->Object.Reset();
			}

			// Clear what the controller last produced. The post op still runs on frames where we return early,
			// and would otherwise keep reading the same pose, re-detecting the events it had reached.
			Desc.Controller->AutoEncoder->SetDefaultPoseData(PrevPoseData->View(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);
			Desc.Controller->AutoEncoder->SetDefaultPoseData(CurrPoseData->View(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);

			bPoseStateRequiresReset = true;
			bControlsValid = false;
			return;
		}

		// Set Control Vector

		{
			UE::AnimGen::FSpinLockScope ObjectLock(ControlObject.ObservationObject->Lock);

			if (ControlObject.IsValid() && ControlObject.IsElementValid(ControlObjectElement))
			{
				UE::Learning::Observation::SetVectorFromObject(
					ControlVector[0],
					ControlSchema.ObservationSchema->Schema,
					ControlSchemaElement.SchemaElement,
					ControlObject.ObservationObject->Object,
					ControlObjectElement.ObjectElement);

				bControlsValid = true;
			}
			else
			{
				// As above, clear what the controller last produced so that the post op does not keep
				// reading it while we are not running
				Desc.Controller->AutoEncoder->SetDefaultPoseData(PrevPoseData->View(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);
				Desc.Controller->AutoEncoder->SetDefaultPoseData(CurrPoseData->View(), Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);

				bPoseStateRequiresReset = true;
				bControlsValid = false;
				return;
			}
		}

		// Reset Control Object

		{
			UE::AnimGen::FSpinLockScope ObjectLock(ControlObject.ObservationObject->Lock);

			ControlObject.ObservationObject->Object.Reset();
		}

		// Clamp Control Vectors

		UE::Learning::Observation::ClampToObservationDistributionMinMax(
			ControlVector[0],
			Desc.Controller->ControlVectorDistributionMins,
			Desc.Controller->ControlVectorDistributionMaxs,
			ControlSchema.ObservationSchema->Schema,
			ControlSchemaElement.SchemaElement);

		// Reset Pose

		UAnimGenAutoEncoder* AutoEncoder = Desc.Controller->AutoEncoder;
		check(AutoEncoder && AutoEncoder->IsValid());

		if (bPoseStateRequiresReset)
		{
			// Set to default

			AutoEncoder->SetDefaultPoseData(PrevPoseData->View(), AutoEncoder->AutoEncodedRequiredBoneIndices);
			AutoEncoder->SetDefaultPoseData(CurrPoseData->View(), AutoEncoder->AutoEncodedRequiredBoneIndices);

			// Reset To default pose

			CurrPoseData->RootData.RootLocations[0] = FVector::ZeroVector;
			CurrPoseData->RootData.RootRotations[0] = FQuat4f::Identity;
			CurrPoseData->RootData.RootScales[0] = FVector3f::OneVector;

			PrevPoseData->RootData.RootLocations[0] = FVector::ZeroVector;
			PrevPoseData->RootData.RootRotations[0] = FQuat4f::Identity;
			PrevPoseData->RootData.RootScales[0] = FVector3f::OneVector;

			AutoEncoder->ToPoseVectors(PoseVector, CurrPoseData->ConstView(), AutoEncoder->AutoEncodedRequiredBoneIndices);
			AutoEncoder->ClampPoseVectors(PoseVector);
			AutoEncoder->NormalizePoseVectors(PoseVector);

			// Encode Pose Vector

			if (EncoderInference->GetInputSize() == PoseVector.Num<1>() &&
				EncoderInference->GetOutputSize() == UnnormalizedEncodedPoseVector.Num<1>())
			{
				EncoderInference->Evaluate(UnnormalizedEncodedPoseVector, PoseVector);
			}
			else
			{
				UE::Learning::Array::Zero(UnnormalizedEncodedPoseVector);
			}

			// Normalize Encoded Pose Vector

			Desc.Controller->NormalizeEncodedPoseVectors(EncodedPoseVector, UnnormalizedEncodedPoseVector);
			Desc.Controller->ClampNormalizedPoseVectorsInplace(EncodedPoseVector);
		}

		// Evaluate Control Encoder

		if (ControlVector.Num<1>() == ControlEncoderInference->GetInputSize() &&
			EncodedControlVector.Num<1>() == ControlEncoderInference->GetOutputSize())
		{
			ControlEncoderInference->Evaluate(EncodedControlVector, ControlVector);
		}
		else
		{
			UE::Learning::Array::Zero(EncodedControlVector);
		}

		// Evaluate Denoiser

		if (DenoiserInputVector.Num() == LOD0Inference->GetInputSize() &&
			DenoiserInputVector.Num() == LOD1Inference->GetInputSize() &&
			DenoiserInputVector.Num() == LOD2Inference->GetInputSize() &&
			EncodedPoseVectorBlock.Num() == LOD0Inference->GetOutputSize() &&
			EncodedPoseVectorBlock.Num() == LOD1Inference->GetOutputSize() &&
			EncodedPoseVectorBlock.Num() == LOD2Inference->GetOutputSize())
		{
			const bool bForceEvaluation = Desc.bForceEvaluation.GetValue(Context.GetVariablesOwner());
			const float EvaluationPeriodInFrames = Desc.EvaluationPeriodInFrames.GetValue(Context.GetVariablesOwner());

			if (bForceEvaluation || bPoseStateRequiresReset || EvaluationPeriodInFrames == 0.0f || (BlockTime + Context.GetDeltaTime()) * Desc.Controller->FrameRate.AsDecimal() >= EvaluationPeriodInFrames)
			{
				UE::Learning::Random::SampleClippedGaussianArray(EncodedPoseVectorBlock.Flatten(), RandomState, 0.0f, 1.0f, 3.0f);
				Desc.Controller->ScaleSamplingNoiseInplace(EncodedPoseVectorBlock);

				UE::Learning::Array::Copy(DenoiserInputVector[0].Slice(0 * EncodedPoseVectorSize, EncodedPoseVectorSize), EncodedPoseVector[0]);
				UE::Learning::Array::Copy(DenoiserInputVector[0].Slice(1 * EncodedPoseVectorSize, EncodedPoseVectorSize), EncodedPoseVectorBlock[0]);
				UE::Learning::Array::Copy(DenoiserInputVector[0].Slice(2 * EncodedPoseVectorSize, EncodedPoseVectorSize), EncodedPoseVectorBlock[1]);
				UE::Learning::Array::Copy(DenoiserInputVector[0].Slice(3 * EncodedPoseVectorSize, EncodedPoseVectorSize), EncodedPoseVectorBlock[2]);
				UE::Learning::Array::Copy(DenoiserInputVector[0].Slice(4 * EncodedPoseVectorSize, EncodedPoseVectorSize), EncodedPoseVectorBlock[3]);
				UE::Learning::Array::Copy(DenoiserInputVector[0].Slice(5 * EncodedPoseVectorSize, EncodedControlVectorSize), EncodedControlVector[0]);

				const int32 LODLevel = Desc.LODLevel.GetValue(Context.GetVariablesOwner());

				switch (LODLevel)
				{
				default:
				case 0: LOD0Inference->Evaluate(TLearningArrayView<2, float>(EncodedPoseVectorBlock.GetData(), { 1, 4 * EncodedPoseVectorSize }), DenoiserInputVector); break;
				case 1: LOD1Inference->Evaluate(TLearningArrayView<2, float>(EncodedPoseVectorBlock.GetData(), { 1, 4 * EncodedPoseVectorSize }), DenoiserInputVector); break;
				case 2: LOD2Inference->Evaluate(TLearningArrayView<2, float>(EncodedPoseVectorBlock.GetData(), { 1, 4 * EncodedPoseVectorSize }), DenoiserInputVector); break;
				}

				BlockTime = Context.GetDeltaTime();
			}
			else
			{
				BlockTime += Context.GetDeltaTime();
			}

			// Interpolate / Extrapolate using BlockTime

			const float PoseIndex = BlockTime * Desc.Controller->FrameRate.AsDecimal();

			if (PoseIndex <= 1.0f)
			{
				UE::AnimDatabase::Math::LerpToTargetInplace(
					EncodedPoseVector[0],
					EncodedPoseVectorBlock[0],
					FMath::Clamp(PoseIndex, 0.0f, 1.0f));
			}
			else if (PoseIndex > 1.0f && PoseIndex <= 2.0f)
			{
				UE::AnimDatabase::Math::ArrayInterpolateLinear(
					EncodedPoseVector[0],
					EncodedPoseVectorBlock[0],
					EncodedPoseVectorBlock[1],
					FMath::Clamp(PoseIndex - 1.0f, 0.0f, 1.0f));
			}
			else if (PoseIndex > 2.0f && PoseIndex <= 4.0f)
			{
				UE::AnimDatabase::Math::ArrayInterpolateLinear(
					EncodedPoseVector[0],
					EncodedPoseVectorBlock[1],
					EncodedPoseVectorBlock[2],
					FMath::Clamp((PoseIndex - 2.0f) / 2.0f, 0.0f, 1.0f));
			}
			else if (PoseIndex > 4.0f && PoseIndex <= 8.0f)
			{
				UE::AnimDatabase::Math::ArrayInterpolateLinear(
					EncodedPoseVector[0],
					EncodedPoseVectorBlock[2],
					EncodedPoseVectorBlock[3],
					FMath::Clamp((PoseIndex - 4.0f) / 4.0f, 0.0f, 1.0f));
			}
			else
			{
				UE::Learning::Array::Copy(EncodedPoseVector[0], EncodedPoseVectorBlock[3]);
			}

			// Clamp in-place

			Desc.Controller->ClampNormalizedPoseVectorsInplace(EncodedPoseVector);
		}

		// Evaluate Decoder

		Desc.Controller->DenormalizeEncodedPoseVectors(UnnormalizedEncodedPoseVector, EncodedPoseVector);

		if (DecoderInference->GetInputSize() == UnnormalizedEncodedPoseVector.Num<1>() &&
			DecoderInference->GetOutputSize() == PoseVector.Num<1>())
		{
			DecoderInference->Evaluate(PoseVector, UnnormalizedEncodedPoseVector);
		}
		else
		{
			UE::Learning::Array::Zero(PoseVector);
		}

		// Update Previous Pose

		*PrevPoseData = *CurrPoseData;

		// Update Pose

		AutoEncoder->DenormalizePoseVectors(PoseVector);
		AutoEncoder->ClampPoseVectors(PoseVector);
		AutoEncoder->FromPoseVectors(OutputPoseData.View(), PoseVector,
			{ FVector::ZeroVector },
			{ FQuat4f::Identity },
			Desc.Controller->AutoEncoder->AutoEncodedRequiredBoneIndices);

		CurrPoseData->RootData = OutputPoseData.RootData;

		if (bPoseStateRequiresReset)
		{
			CurrPoseData->LocalBoneData = OutputPoseData.LocalBoneData;
			CurrPoseData->AttributeData = OutputPoseData.AttributeData;
		}
		else
		{
			UE::AnimDatabase::PoseData::DampInplaceUsingAdaptiveVelocityIntegrationMix(
				CurrPoseData->LocalBoneData.View(),
				OutputPoseData.LocalBoneData.ConstView(),
				Context.GetDeltaTime(),
				Desc.MinPoseSmoothingTime,
				Desc.MaxPoseSmoothingTime,
				Desc.VelocitySmoothingTime);

			UE::AnimDatabase::PoseData::DampAttributesInPlace(
				CurrPoseData->AttributeData.View(),
				OutputPoseData.AttributeData.ConstView(),
				Context.GetDeltaTime(),
				Desc.AttributeSmoothingTime);
		}

		// Apply Root Deadzone

		if (Desc.bApplyRootVelocityDeadzone)
		{
			if (CurrPoseData->RootData.RootLinearVelocities[0].SquaredLength() < FMath::Square(Desc.RootLinearVelocityDeadzone))
			{
				CurrPoseData->RootData.RootLinearVelocities[0] = FVector3f::ZeroVector;
			}

			if (CurrPoseData->RootData.RootAngularVelocities[0].SquaredLength() < FMath::Square(FMath::DegreesToRadians(Desc.RootAngularVelocityDeadzone)))
			{
				CurrPoseData->RootData.RootAngularVelocities[0] = FVector3f::ZeroVector;
			}
		}

		// Update Delta Time

		LoadPoseOp.SetDeltaTime(Context.GetDeltaTime());

		// Reset of pose state done

		bPoseStateRequiresReset = false;
	}

	void FUAFAnimGenControllerNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFAnimGenControllerNode* That = static_cast<FUAFAnimGenControllerNode*>(This);

		// Keeps the Anim Notifies and other properties the AnimOp was passed referenced
		Collector.AddPropertyReferencesWithStructARO(FUAFLoadAnimDatabasePoseAnimOp::StaticStruct(), &That->LoadPoseOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFAnimGenControllerNode::GetDebugName() const
	{
		static const FString Name = TEXT("AnimGenController Node");
		return Name;
	}

	UStruct* FUAFAnimGenControllerNode::GetDebugStruct() const
	{
		return FUAFAnimGenControllerNodeDesc::StaticStruct();
	}
#endif
	
} // namespace UE::UAF
