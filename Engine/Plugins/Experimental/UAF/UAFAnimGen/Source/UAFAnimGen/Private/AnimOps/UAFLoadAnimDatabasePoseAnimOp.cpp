// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimOps/UAFLoadAnimDatabasePoseAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

#include "Animation/AnimationAsset.h"
#include "Animation/AnimRootMotionProvider.h"

#include "AnimDatabaseFrameAttribute.h"
#include "AnimDatabasePose.h"
#include "AnimGenLog.h"

namespace UE::UAF
{
	// Returns if the given pose data attribute type can be written as an animation attribute
	static bool CanAttributeTypeBeOutputAsAttribute(const EAnimDatabaseAttributeType AttributeType)
	{
		switch (AttributeType)
		{
		case EAnimDatabaseAttributeType::Bool:
		case EAnimDatabaseAttributeType::Float:
		case EAnimDatabaseAttributeType::Angle:
		case EAnimDatabaseAttributeType::Location:
		case EAnimDatabaseAttributeType::Scale:
		case EAnimDatabaseAttributeType::LinearVelocity:
		case EAnimDatabaseAttributeType::AngularVelocity:
		case EAnimDatabaseAttributeType::ScalarVelocity:
		case EAnimDatabaseAttributeType::Direction:
		case EAnimDatabaseAttributeType::Rotation:
		case EAnimDatabaseAttributeType::Transform:
			return true;

		default:
			return false;
		}
	}

	FUAFLoadAnimDatabasePoseAnimOp::FUAFLoadAnimDatabasePoseAnimOp()
		: FUAFAnimOp(0, 1)
	{
		InitializeAs<FUAFLoadAnimDatabasePoseAnimOp>();
	}

	void FUAFLoadAnimDatabasePoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "DeltaTime", DeltaTime);

		const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

		FPoseValueBundleStack ValueBundle(AnimOpEvaluationContext.GetNamedSet());

		// Only build a pose if we have at least one frame of bone data to read from
		if (PoseData && PoseData->GetFrameNum() > 0 && PoseData->GetBoneNum() > 0)
		{
			// Default initialize the bound value maps to the local-space reference pose so that every bone in
			// the named set has a valid value, even those not present in the pose data.
			ValueBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local, /*bIsAdditive*/ false));

			// Output Bone Transforms

			if (TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = ValueBundle.FindBoneTransforms())
			{
				const FTypedSetSchema& BoneTypedSet = BoneTransforms->GetTypedSet();

				const int32 SetBoneNum = BoneTypedSet.Num();

				for (int32 SetBoneIdx = 0; SetBoneIdx < SetBoneNum; SetBoneIdx++)
				{
					// Create the Attribute Index from the set index
					const FAttributeSetIndex AttributeIdx(SetBoneIdx);

					// Find the matching AnimDatabasePose Bone Index by name
					const int32 LocalBoneIdx = BoneNames.Find(BoneTypedSet.GetName(AttributeIdx));
					if (LocalBoneIdx == INDEX_NONE) { continue; }

					// Find the entry for this AnimDatabasePose Bone index in the provided PoseData
					const int32 RequiredBoneIdx = BoneIndices.Find(LocalBoneIdx);
					if (RequiredBoneIdx == INDEX_NONE) { continue; }

					// Compose the local bone transform from the pose data and write it into the bundle
					const FVector Location = (FVector)PoseData->LocalBoneData.BoneLocations[0][RequiredBoneIdx];
					const FQuat Rotation = ((FQuat)PoseData->LocalBoneData.BoneRotations[0][RequiredBoneIdx]).GetNormalized();
					const FVector Scale = (FVector)PoseData->LocalBoneData.BoneScales[0][RequiredBoneIdx];

					BoneTransforms->SetValue(AttributeIdx, FBoneTransformAnimationAttribute{ FTransform(Rotation, Location, Scale) });
				}
			}

			// Output Root Motion

			if (DeltaTime > UE_SMALL_NUMBER)
			{
				const FTypedSetSchema* AttributeTypedSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>();
				if (AttributeTypedSet != nullptr)
				{
					const FAttributeSetIndex SetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
					if (SetIndex.IsValid())
					{
						FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
						TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);

						FVector LocalRootLinearVelocity = (FVector)PoseData->RootData.RootRotations[0].UnrotateVector(
							PoseData->RootData.RootLinearVelocities[0]);

						FVector LocalRootAngularVelocity = (FVector)PoseData->RootData.RootRotations[0].UnrotateVector(
							PoseData->RootData.RootAngularVelocities[0]);

						Map->SetValue(SetIndex, FTransformAnimationAttribute{ FTransform(
							FQuat::MakeFromRotationVector(DeltaTime * LocalRootAngularVelocity),
							DeltaTime * LocalRootLinearVelocity) });
					}
				}
			}

			// Output Curves and Attributes

			if (!CurveOutputs.IsEmpty() || !AttributeOutputs.IsEmpty())
			{
				if (!bOutputAttributesResolved)
				{
					ResolveOutputAttributes();
				}

				OutputCurves(ValueBundle);
				OutputAttributes(ValueBundle);
			}
		}

		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(ValueBundle)));
	}

	void FUAFLoadAnimDatabasePoseAnimOp::OutputCurves(FPoseValueBundle& ValueBundle) const
	{
		// Curves are written as unbound values so that their names don't need to be part of the pose's named set
		TUnboundValueMap<FFloatAnimationAttribute>* FloatCurves = ValueBundle.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();
		if (FloatCurves == nullptr) { return; }

		const UE::AnimDatabase::FPoseAttributeData& AttributeData = PoseData->AttributeData;

		const int32 CurveOutputNum = CurveOutputs.Num();
		for (int32 OutputIdx = 0; OutputIdx < CurveOutputNum; OutputIdx++)
		{
			const int32 AttributeIdx = CurveAttributeIndices[OutputIdx];
			if (AttributeIdx == INDEX_NONE) { continue; }

			const FUAFAnimDatabasePoseCurveOutput& CurveOutput = CurveOutputs[OutputIdx];

			const bool bAttributeActive = AttributeData.GetAttributeActive(0, AttributeIdx);

			float CurveValue = 0.0f;

			if (CurveOutput.bOutputAttributeActive)
			{
				CurveValue = bAttributeActive ? 1.0f : 0.0f;
			}
			else if (bAttributeActive)
			{
				// Attribute types other than these are rejected when the outputs are resolved
				switch (AttributeData.GetAttributeType(AttributeIdx))
				{
				case EAnimDatabaseAttributeType::Bool: CurveValue = AttributeData.GetBool(0, AttributeIdx) ? 1.0f : 0.0f; break;
				case EAnimDatabaseAttributeType::Float: CurveValue = AttributeData.GetFloat(0, AttributeIdx); break;
				case EAnimDatabaseAttributeType::Angle: CurveValue = FMath::RadiansToDegrees(AttributeData.GetAngle(0, AttributeIdx)); break;
				default: checkNoEntry(); break;
				}
			}
			else
			{
				continue;
			}

			FloatCurves->Add(CurveOutput.OutputCurveName, FFloatAnimationAttribute{ CurveValue });
		}
	}

	void FUAFLoadAnimDatabasePoseAnimOp::OutputAttributes(FPoseValueBundle& ValueBundle) const
	{
		// Attributes are written as unbound values so that their names don't need to be part of the pose's named set
		FUnboundMapCollection& UnboundValues = ValueBundle.GetUnboundValueMaps();

		const UE::AnimDatabase::FPoseAttributeData& AttributeData = PoseData->AttributeData;

		const int32 AttributeOutputNum = AttributeOutputs.Num();
		for (int32 OutputIdx = 0; OutputIdx < AttributeOutputNum; OutputIdx++)
		{
			const int32 AttributeIdx = OutputAttributeIndices[OutputIdx];
			if (AttributeIdx == INDEX_NONE) { continue; }

			const FUAFAnimDatabasePoseAttributeOutput& AttributeOutput = AttributeOutputs[OutputIdx];
			const FName OutputName = AttributeOutput.OutputAttributeName;

			const bool bAttributeActive = AttributeData.GetAttributeActive(0, AttributeIdx);

			if (AttributeOutput.bOutputAttributeActive)
			{
				if (TUnboundValueMap<FIntegerAnimationAttribute>* Integers = UnboundValues.FindOrAdd<FIntegerAnimationAttribute>())
				{
					Integers->Add(OutputName, FIntegerAnimationAttribute{ bAttributeActive ? 1 : 0 });
				}
				continue;
			}

			if (!bAttributeActive) { continue; }

			// Attribute types other than these are rejected when the outputs are resolved
			switch (AttributeData.GetAttributeType(AttributeIdx))
			{
			case EAnimDatabaseAttributeType::Bool:
				if (TUnboundValueMap<FIntegerAnimationAttribute>* Integers = UnboundValues.FindOrAdd<FIntegerAnimationAttribute>())
				{
					Integers->Add(OutputName, FIntegerAnimationAttribute{ AttributeData.GetBool(0, AttributeIdx) ? 1 : 0 });
				}
				break;

			case EAnimDatabaseAttributeType::Float:
				if (TUnboundValueMap<FFloatAnimationAttribute>* Floats = UnboundValues.FindOrAdd<FFloatAnimationAttribute>())
				{
					Floats->Add(OutputName, FFloatAnimationAttribute{ AttributeData.GetFloat(0, AttributeIdx) });
				}
				break;

			case EAnimDatabaseAttributeType::Angle:
				if (TUnboundValueMap<FFloatAnimationAttribute>* Floats = UnboundValues.FindOrAdd<FFloatAnimationAttribute>())
				{
					Floats->Add(OutputName, FFloatAnimationAttribute{ FMath::RadiansToDegrees(AttributeData.GetAngle(0, AttributeIdx)) });
				}
				break;

			case EAnimDatabaseAttributeType::Location:
				if (TUnboundValueMap<FVectorAnimationAttribute>* Vectors = UnboundValues.FindOrAdd<FVectorAnimationAttribute>())
				{
					Vectors->Add(OutputName, FVectorAnimationAttribute{ (FVector)AttributeData.GetLocation(0, AttributeIdx) });
				}
				break;

			case EAnimDatabaseAttributeType::Scale:
				if (TUnboundValueMap<FVectorAnimationAttribute>* Vectors = UnboundValues.FindOrAdd<FVectorAnimationAttribute>())
				{
					Vectors->Add(OutputName, FVectorAnimationAttribute{ (FVector)AttributeData.GetScale(0, AttributeIdx) });
				}
				break;

			case EAnimDatabaseAttributeType::LinearVelocity:
				if (TUnboundValueMap<FVectorAnimationAttribute>* Vectors = UnboundValues.FindOrAdd<FVectorAnimationAttribute>())
				{
					Vectors->Add(OutputName, FVectorAnimationAttribute{ (FVector)AttributeData.GetLinearVelocity(0, AttributeIdx) });
				}
				break;

			case EAnimDatabaseAttributeType::AngularVelocity:
				if (TUnboundValueMap<FVectorAnimationAttribute>* Vectors = UnboundValues.FindOrAdd<FVectorAnimationAttribute>())
				{
					Vectors->Add(OutputName, FVectorAnimationAttribute{ (FVector)FMath::RadiansToDegrees(AttributeData.GetAngularVelocity(0, AttributeIdx)) });
				}
				break;

			case EAnimDatabaseAttributeType::ScalarVelocity:
				if (TUnboundValueMap<FVectorAnimationAttribute>* Vectors = UnboundValues.FindOrAdd<FVectorAnimationAttribute>())
				{
					Vectors->Add(OutputName, FVectorAnimationAttribute{ (FVector)AttributeData.GetScalarVelocity(0, AttributeIdx) });
				}
				break;

			case EAnimDatabaseAttributeType::Direction:
				if (TUnboundValueMap<FVectorAnimationAttribute>* Vectors = UnboundValues.FindOrAdd<FVectorAnimationAttribute>())
				{
					Vectors->Add(OutputName, FVectorAnimationAttribute{ ((FVector)AttributeData.GetDirection(0, AttributeIdx)).GetSafeNormal() });
				}
				break;

			case EAnimDatabaseAttributeType::Rotation:
				if (TUnboundValueMap<FQuaternionAnimationAttribute>* Quaternions = UnboundValues.FindOrAdd<FQuaternionAnimationAttribute>())
				{
					Quaternions->Add(OutputName, FQuaternionAnimationAttribute{ ((FQuat)AttributeData.GetRotation(0, AttributeIdx)).GetNormalized() });
				}
				break;

			case EAnimDatabaseAttributeType::Transform:
				if (TUnboundValueMap<FTransformAnimationAttribute>* Transforms = UnboundValues.FindOrAdd<FTransformAnimationAttribute>())
				{
					const FTransform3f Transform = AttributeData.GetTransform(0, AttributeIdx);

					Transforms->Add(OutputName, FTransformAnimationAttribute{ FTransform(
						((FQuat)Transform.GetRotation()).GetNormalized(),
						(FVector)Transform.GetLocation(),
						(FVector)Transform.GetScale3D()) });
				}
				break;

			default:
				checkNoEntry();
				break;
			}
		}
	}

	void FUAFLoadAnimDatabasePoseAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		// Only built when there are notify outputs to emit
		if (!AnimNotifyEntries) { return; }

		// Only output notifies if we have at least one frame of attribute data to read from
		if (!PoseData || PoseData->GetFrameNum() == 0 || PoseData->GetAttributeNum() == 0) { return; }

		if (!bOutputAttributesResolved)
		{
			ResolveOutputAttributes();
		}

		const UE::AnimDatabase::FPoseAttributeData& AttributeData = PoseData->AttributeData;

		TArray<FUAFNotifyDispatchEntry>& Notifies = Evaluator.GetNotifies();

		// Only used to stamp the blending out state onto the notify references, which is otherwise not settable
		FAnimTickRecord TickRecord;
		TickRecord.bActiveContext = !bCapturedNotifyIsBlendingOut;

		// Output Anim Notifies for any events which have been reached since the previous frame

		const int32 AnimNotifyOutputNum = AnimNotifyOutputs.Num();

		if (PrevPoseData && PrevPoseData->GetAttributeNum() == AttributeData.GetAttributeNum())
		{
			for (int32 OutputIdx = 0; OutputIdx < AnimNotifyOutputNum; OutputIdx++)
			{
				const int32 AttributeIdx = AnimNotifyAttributeIndices[OutputIdx];
				if (AttributeIdx == INDEX_NONE) { continue; }

				if (!PrevPoseData->AttributeData.GetAttributeActive(0, AttributeIdx) ||
					!AttributeData.GetAttributeActive(0, AttributeIdx))
				{
					continue;
				}

				bool bPrevTimeUntilEventKnown = false;
				bool bCurrTimeUntilEventKnown = false;
				float PrevTimeUntilEvent = UE_MAX_FLT;
				float CurrTimeUntilEvent = UE_MAX_FLT;
				PrevPoseData->AttributeData.GetEvent(bPrevTimeUntilEventKnown, PrevTimeUntilEvent, 0, AttributeIdx);
				AttributeData.GetEvent(bCurrTimeUntilEventKnown, CurrTimeUntilEvent, 0, AttributeIdx);

				const float Apprehension = AnimNotifyOutputs[OutputIdx].Apprehension;

				if (bPrevTimeUntilEventKnown &&
					bCurrTimeUntilEventKnown &&
					PrevTimeUntilEvent > Apprehension &&
					CurrTimeUntilEvent <= Apprehension &&
					FMath::Abs((PrevTimeUntilEvent - CurrTimeUntilEvent) - DeltaTime) < 0.1f)
				{
					FUAFNotifyDispatchEntry& Entry = Notifies.AddDefaulted_GetRef();
					Entry.Ref = FAnimNotifyEventReference(&AnimNotifyEntries->AnimNotifyEvents[OutputIdx], Evaluator.GetHostObject());
					Entry.Ref.GatherTickRecordData(TickRecord);
					Entry.Weight = CapturedNotifyWeight;
					Entry.bIsBlendingOut = bCapturedNotifyIsBlendingOut;
					Entry.Source = AnimNotifyEntries;
					Entry.InjectionSite = Evaluator.GetInjectionSite();
				}
			}
		}

		// Output Anim Notify States for any attributes which are currently set

		const int32 AnimNotifyStateOutputNum = AnimNotifyStateOutputs.Num();
		for (int32 OutputIdx = 0; OutputIdx < AnimNotifyStateOutputNum; OutputIdx++)
		{
			const int32 AttributeIdx = AnimNotifyAttributeIndices[AnimNotifyOutputNum + OutputIdx];
			if (AttributeIdx == INDEX_NONE) { continue; }

			if (!AttributeData.GetAttributeActive(0, AttributeIdx)) { continue; }

			const EAnimDatabaseAttributeType AttributeType = AttributeData.GetAttributeType(AttributeIdx);

			if (AnimNotifyStateOutputs[OutputIdx].bOutputAttributeActive ||
				(AttributeType == EAnimDatabaseAttributeType::Bool && AttributeData.GetBool(0, AttributeIdx)) ||
				(AttributeType == EAnimDatabaseAttributeType::Float && AttributeData.GetFloat(0, AttributeIdx) != 0.0f))
			{
				FUAFNotifyDispatchEntry& Entry = Notifies.AddDefaulted_GetRef();
				Entry.Ref = FAnimNotifyEventReference(&AnimNotifyEntries->AnimNotifyEvents[AnimNotifyOutputNum + OutputIdx], Evaluator.GetHostObject());
				Entry.Ref.GatherTickRecordData(TickRecord);
				Entry.Weight = CapturedNotifyWeight;
				Entry.bIsBlendingOut = bCapturedNotifyIsBlendingOut;
				Entry.Source = AnimNotifyEntries;
				Entry.InjectionSite = Evaluator.GetInjectionSite();
			}
		}
	}

	void FUAFLoadAnimDatabasePoseAnimOp::ResolveOutputAttributes()
	{
		bOutputAttributesResolved = true;

		const int32 AnimNotifyOutputNum = AnimNotifyOutputs.Num();
		const int32 AnimNotifyStateOutputNum = AnimNotifyStateOutputs.Num();
		const int32 CurveOutputNum = CurveOutputs.Num();
		const int32 AttributeOutputNum = AttributeOutputs.Num();

		AnimNotifyAttributeIndices.Init(INDEX_NONE, AnimNotifyOutputNum + AnimNotifyStateOutputNum);
		CurveAttributeIndices.Init(INDEX_NONE, CurveOutputNum);
		OutputAttributeIndices.Init(INDEX_NONE, AttributeOutputNum);

		if (!PoseData) { return; }

		const UE::AnimDatabase::FPoseAttributeData& AttributeData = PoseData->AttributeData;

		for (int32 OutputIdx = 0; OutputIdx < AnimNotifyOutputNum; OutputIdx++)
		{
			const FUAFAnimDatabasePoseAnimNotifyOutput& AnimNotifyOutput = AnimNotifyOutputs[OutputIdx];

			if (AnimNotifyOutput.AttributeName == NAME_None) { continue; }

			if (!AnimNotifyOutput.AnimNotify)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create Anim Notify from attribute '{AttributeName}' - no Anim Notify class provided.",
					("AttributeName", AnimNotifyOutput.AttributeName));
				continue;
			}

			const int32 AttributeIdx = AttributeData.FindAttribute(AnimNotifyOutput.AttributeName);
			if (AttributeIdx == INDEX_NONE)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create Anim Notify from attribute '{AttributeName}' - not found in the pose data.",
					("AttributeName", AnimNotifyOutput.AttributeName));
				continue;
			}

			if (AttributeData.GetAttributeType(AttributeIdx) != EAnimDatabaseAttributeType::Event)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create Anim Notify from attribute '{AttributeName}' - attribute is not Event type.",
					("AttributeName", AnimNotifyOutput.AttributeName));
				continue;
			}

			AnimNotifyAttributeIndices[OutputIdx] = AttributeIdx;
		}

		for (int32 OutputIdx = 0; OutputIdx < AnimNotifyStateOutputNum; OutputIdx++)
		{
			const FUAFAnimDatabasePoseAnimNotifyStateOutput& AnimNotifyStateOutput = AnimNotifyStateOutputs[OutputIdx];

			if (AnimNotifyStateOutput.AttributeName == NAME_None) { continue; }

			if (!AnimNotifyStateOutput.AnimNotifyState)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create Anim Notify State from attribute '{AttributeName}' - no Anim Notify State class provided.",
					("AttributeName", AnimNotifyStateOutput.AttributeName));
				continue;
			}

			const int32 AttributeIdx = AttributeData.FindAttribute(AnimNotifyStateOutput.AttributeName);
			if (AttributeIdx == INDEX_NONE)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create Anim Notify State from attribute '{AttributeName}' - not found in the pose data.",
					("AttributeName", AnimNotifyStateOutput.AttributeName));
				continue;
			}

			const EAnimDatabaseAttributeType AttributeType = AttributeData.GetAttributeType(AttributeIdx);

			if (!AnimNotifyStateOutput.bOutputAttributeActive &&
				AttributeType != EAnimDatabaseAttributeType::Bool &&
				AttributeType != EAnimDatabaseAttributeType::Float)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create Anim Notify State from attribute '{AttributeName}' - attribute is not Bool or Float type.",
					("AttributeName", AnimNotifyStateOutput.AttributeName));
				continue;
			}

			AnimNotifyAttributeIndices[AnimNotifyOutputNum + OutputIdx] = AttributeIdx;
		}

		for (int32 OutputIdx = 0; OutputIdx < CurveOutputNum; OutputIdx++)
		{
			const FUAFAnimDatabasePoseCurveOutput& CurveOutput = CurveOutputs[OutputIdx];

			if (CurveOutput.AttributeName == NAME_None) { continue; }
			if (CurveOutput.OutputCurveName == NAME_None) { continue; }

			const int32 AttributeIdx = AttributeData.FindAttribute(CurveOutput.AttributeName);
			if (AttributeIdx == INDEX_NONE)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create curve from attribute '{AttributeName}' - not found in the pose data.",
					("AttributeName", CurveOutput.AttributeName));
				continue;
			}

			const EAnimDatabaseAttributeType AttributeType = AttributeData.GetAttributeType(AttributeIdx);

			if (!CurveOutput.bOutputAttributeActive &&
				AttributeType != EAnimDatabaseAttributeType::Bool &&
				AttributeType != EAnimDatabaseAttributeType::Float &&
				AttributeType != EAnimDatabaseAttributeType::Angle)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create curve from attribute '{AttributeName}' - attribute is not Bool, Float, or Angle type.",
					("AttributeName", CurveOutput.AttributeName));
				continue;
			}

			CurveAttributeIndices[OutputIdx] = AttributeIdx;
		}

		for (int32 OutputIdx = 0; OutputIdx < AttributeOutputNum; OutputIdx++)
		{
			const FUAFAnimDatabasePoseAttributeOutput& AttributeOutput = AttributeOutputs[OutputIdx];

			if (AttributeOutput.AttributeName == NAME_None) { continue; }
			if (AttributeOutput.OutputAttributeName == NAME_None) { continue; }

			const int32 AttributeIdx = AttributeData.FindAttribute(AttributeOutput.AttributeName);
			if (AttributeIdx == INDEX_NONE)
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create attribute from attribute '{AttributeName}' - not found in the pose data.",
					("AttributeName", AttributeOutput.AttributeName));
				continue;
			}

			if (!AttributeOutput.bOutputAttributeActive && !CanAttributeTypeBeOutputAsAttribute(AttributeData.GetAttributeType(AttributeIdx)))
			{
				UE_LOGFMT(LogAnimGen, Warning, "Cannot create attribute from attribute '{AttributeName}' - attribute type is not supported.",
					("AttributeName", AttributeOutput.AttributeName));
				continue;
			}

			OutputAttributeIndices[OutputIdx] = AttributeIdx;
		}
	}

	void FUAFLoadAnimDatabasePoseAnimOp::SetPoseData(const TSharedPtr<UE::AnimDatabase::FPoseData>& InPoseData, const TArrayView<const FName> InBoneNames, const TArrayView<const int32> InBoneIndices)
	{
		PoseData = InPoseData;
		BoneNames = InBoneNames;
		BoneIndices = InBoneIndices;

		bOutputAttributesResolved = false;
	}

	void FUAFLoadAnimDatabasePoseAnimOp::SetPrevPoseData(const TSharedPtr<UE::AnimDatabase::FPoseData>& InPrevPoseData)
	{
		PrevPoseData = InPrevPoseData;
	}

	void FUAFLoadAnimDatabasePoseAnimOp::SetDeltaTime(float InDeltaTime)
	{
		DeltaTime = InDeltaTime;
	}

	void FUAFLoadAnimDatabasePoseAnimOp::SetAnimNotifyOutputs(
		const TArrayView<const FUAFAnimDatabasePoseAnimNotifyOutput> InAnimNotifyOutputs,
		const TArrayView<const FUAFAnimDatabasePoseAnimNotifyStateOutput> InAnimNotifyStateOutputs)
	{
		AnimNotifyOutputs = InAnimNotifyOutputs;
		AnimNotifyStateOutputs = InAnimNotifyStateOutputs;

		// Release any entries we were holding onto. Anything already dispatched from them keeps them alive.

		AnimNotifyEntries.Reset();

		bOutputAttributesResolved = false;

		const int32 AnimNotifyEventNum = AnimNotifyOutputs.Num() + AnimNotifyStateOutputs.Num();
		if (AnimNotifyEventNum == 0) { return; }

		// Build the notify event for every entry up-front so that they keep stable addresses

		AnimNotifyEntries = MakeShared<FLoadAnimDatabasePoseAnimNotifyEntries>();
		AnimNotifyEntries->AnimNotifyEvents.Reserve(AnimNotifyEventNum);

		// The notifies we emit are the class default objects of the provided classes

		// Entries are positional, so an event is added for every entry of the tables, and left empty when no class is provided

		for (const FUAFAnimDatabasePoseAnimNotifyOutput& AnimNotifyOutput : AnimNotifyOutputs)
		{
			FAnimNotifyEvent& NotifyEvent = AnimNotifyEntries->AnimNotifyEvents.AddDefaulted_GetRef();

			if (!AnimNotifyOutput.AnimNotify) { continue; }

			NotifyEvent.Notify = AnimNotifyOutput.AnimNotify.GetDefaultObject();
			NotifyEvent.NotifyName = AnimNotifyOutput.AttributeName;
		}

		for (const FUAFAnimDatabasePoseAnimNotifyStateOutput& AnimNotifyStateOutput : AnimNotifyStateOutputs)
		{
			FAnimNotifyEvent& NotifyEvent = AnimNotifyEntries->AnimNotifyEvents.AddDefaulted_GetRef();

			if (!AnimNotifyStateOutput.AnimNotifyState) { continue; }

			NotifyEvent.NotifyStateClass = AnimNotifyStateOutput.AnimNotifyState.GetDefaultObject();
			NotifyEvent.NotifyName = AnimNotifyStateOutput.AttributeName;
		}
	}

	void FUAFLoadAnimDatabasePoseAnimOp::SetCurveOutputs(const TArrayView<const FUAFAnimDatabasePoseCurveOutput> InCurveOutputs)
	{
		CurveOutputs = InCurveOutputs;

		bOutputAttributesResolved = false;
	}

	void FUAFLoadAnimDatabasePoseAnimOp::SetAttributeOutputs(const TArrayView<const FUAFAnimDatabasePoseAttributeOutput> InAttributeOutputs)
	{
		AttributeOutputs = InAttributeOutputs;

		bOutputAttributesResolved = false;
	}

	void FUAFLoadAnimDatabasePoseAnimOp::SetCapturedNotifyState(float InWeight, bool bInIsBlendingOut)
	{
		CapturedNotifyWeight = InWeight;
		bCapturedNotifyIsBlendingOut = bInIsBlendingOut;
	}
}
