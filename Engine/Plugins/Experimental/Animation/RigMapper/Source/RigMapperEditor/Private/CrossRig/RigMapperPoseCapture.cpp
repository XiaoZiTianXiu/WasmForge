// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPoseCapture.h"

#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "CrossRig/RigMapperRigDescriptorBuilder.h"
#include "Misc/MemStack.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Rigs/RigHierarchyElements.h"

bool FRigMapperPoseCapture::CaptureFromComponentCurves(
	const USkeletalMeshComponent* InComponent,
	FRigMapperPoseSnapshot& OutBuffer,
	FString& OutError)
{
	if (InComponent == nullptr)
	{
		OutError = TEXT("No component to capture from.");
		return false;
	}

	// The evaluated pose, not the animation asset: retargeting, additives and blending are already
	// resolved here, matching what FRigMapperPreviewEvaluator feeds the definition.
	FRigMapperPoseSnapshot Captured;
	InComponent->GetAnimationCurves().ForEachElement(
		[&Captured](const UE::Anim::FCurveElement& InElement)
		{
			Captured.SetValue(InElement.Name.ToString(), static_cast<double>(InElement.Value));
		});

	if (Captured.IsEmpty())
	{
		OutError = TEXT("The component exposed no curves - it may not have ticked to a pose yet.");
		return false;
	}

	Captured.Provider = ERigMapperPoseCaptureProvider::Curves;
	Captured.CapturedAtUtc = FDateTime::UtcNow();
	OutBuffer = MoveTemp(Captured);
	return true;
}

bool FRigMapperPoseCapture::CaptureFromAnimSequence(
	const UAnimSequence* InSequence,
	float InTimeSeconds,
	FRigMapperPoseSnapshot& OutBuffer,
	FString& OutError)
{
	if (InSequence == nullptr)
	{
		OutError = TEXT("No animation sequence to sample.");
		return false;
	}

	const float SampleTime = FMath::Clamp(InTimeSeconds, 0.0f, InSequence->GetPlayLength());
	FAnimExtractContext ExtractContext(static_cast<double>(SampleTime));

	// Capture can run from a Slate action, outside the animation tick's stack-allocation scope.
	FMemMark Mark(FMemStack::Get());
	FBlendedCurve BlendedCurve;
	InSequence->EvaluateCurveData(BlendedCurve, ExtractContext, /*bForceUseRawData=*/true);

	FRigMapperPoseSnapshot Captured;
	BlendedCurve.ForEachElement(
		[&Captured](const UE::Anim::FCurveElement& InElement)
		{
			Captured.SetValue(InElement.Name.ToString(), static_cast<double>(InElement.Value));
		});

	if (Captured.IsEmpty())
	{
		OutError = FString::Printf(TEXT("'%s' carries no curve data at %.3fs."),
			*InSequence->GetName(), SampleTime);
		return false;
	}

	Captured.Provider = ERigMapperPoseCaptureProvider::AnimFrame;
	Captured.CapturedAtUtc = FDateTime::UtcNow();
	OutBuffer = MoveTemp(Captured);
	return true;
}

bool FRigMapperPoseCapture::CaptureFromControlRig(
	const UControlRig* InControlRig,
	FRigMapperPoseSnapshot& OutBuffer,
	FString& OutError)
{
	if (InControlRig == nullptr)
	{
		OutError = TEXT("No control rig to capture from.");
		return false;
	}

	const URigHierarchy* Hierarchy = InControlRig->GetHierarchy();
	if (Hierarchy == nullptr)
	{
		OutError = FString::Printf(TEXT("'%s' has no hierarchy."), *InControlRig->GetName());
		return false;
	}

	FRigMapperPoseSnapshot Captured;

	for (const FRigControlElement* Control : Hierarchy->GetControlElements())
	{
		if (Control == nullptr)
		{
			continue;
		}

		const ERigControlType ControlType = Hierarchy->GetControlType(Control);
		const FString ControlName = Control->GetFName().ToString();

		// Names come from the descriptor builder's expansion so a captured channel joins against the
		// rig descriptor and the definition; values must be expanded in the SAME order.
		TArray<FString> ChannelNames;
		FRigMapperRigDescriptorBuilder::AppendControlChannelNames(ControlName, ControlType, ChannelNames);
		if (ChannelNames.IsEmpty())
		{
			continue;
		}

		const FRigControlValue Value = Hierarchy->GetControlValue(
			Control->GetKey(),
			ERigControlValueType::Current);

		TArray<double, TInlineAllocator<9>> ChannelValues;
		switch (ControlType)
		{
		case ERigControlType::Bool:
			ChannelValues.Add(Value.Get<bool>() ? 1.0 : 0.0);
			break;

		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
			ChannelValues.Add(static_cast<double>(Value.Get<float>()));
			break;

		case ERigControlType::Integer:
			ChannelValues.Add(static_cast<double>(Value.Get<int32>()));
			break;

		case ERigControlType::Vector2D:
		{
			const FVector3f VectorValue = Value.Get<FVector3f>();
			ChannelValues.Add(static_cast<double>(VectorValue.X));
			ChannelValues.Add(static_cast<double>(VectorValue.Y));
			break;
		}

		case ERigControlType::Position:
		case ERigControlType::Scale:
		{
			const FVector3f VectorValue = Value.Get<FVector3f>();
			ChannelValues.Add(static_cast<double>(VectorValue.X));
			ChannelValues.Add(static_cast<double>(VectorValue.Y));
			ChannelValues.Add(static_cast<double>(VectorValue.Z));
			break;
		}

		case ERigControlType::Rotator:
		{
			// Stored as Euler axes in FVector3f: X=Roll, Y=Pitch, Z=Yaw - matching
			// GetChannelIndexFromCurveName's .rx/.ry/.rz -> Rotation.X/Y/Z.
			const FVector3f EulerAxes = Value.Get<FVector3f>();
			ChannelValues.Add(static_cast<double>(EulerAxes.X));
			ChannelValues.Add(static_cast<double>(EulerAxes.Y));
			ChannelValues.Add(static_cast<double>(EulerAxes.Z));
			break;
		}

		case ERigControlType::TransformNoScale:
		case ERigControlType::Transform:
		case ERigControlType::EulerTransform:
		{
			// Packed storage types (FTransform_Float, ...) are not public; GetAsTransform is.
			// Primary axis is unused for these control types.
			const FTransform TransformValue = Value.GetAsTransform(ControlType, ERigControlAxis::X);
			const FVector Translation = TransformValue.GetTranslation();
			const FRotator Rotation = TransformValue.GetRotation().Rotator();
			const FVector Scale = TransformValue.GetScale3D();
			ChannelValues.Add(Translation.X);
			ChannelValues.Add(Translation.Y);
			ChannelValues.Add(Translation.Z);
			ChannelValues.Add(static_cast<double>(Rotation.Roll));
			ChannelValues.Add(static_cast<double>(Rotation.Pitch));
			ChannelValues.Add(static_cast<double>(Rotation.Yaw));
			ChannelValues.Add(Scale.X);
			ChannelValues.Add(Scale.Y);
			ChannelValues.Add(Scale.Z);
			break;
		}

		default:
			break;
		}

		// TransformNoScale emits 6 names; extra scale values are simply not consumed.
		if (ChannelValues.Num() < ChannelNames.Num())
		{
			continue;
		}

		for (int32 ChannelIndex = 0; ChannelIndex < ChannelNames.Num(); ++ChannelIndex)
		{
			Captured.SetValue(ChannelNames[ChannelIndex], ChannelValues[ChannelIndex]);
		}
	}

	if (Captured.IsEmpty())
	{
		OutError = FString::Printf(TEXT("'%s' exposed no control values."), *InControlRig->GetName());
		return false;
	}

	Captured.Provider = ERigMapperPoseCaptureProvider::ControlRigControls;
	Captured.CapturedAtUtc = FDateTime::UtcNow();
	OutBuffer = MoveTemp(Captured);
	return true;
}

void FRigMapperPoseCapture::CaptureMappedPose(
	const TMap<FName, float>& InMappedCurves,
	FRigMapperPoseSnapshot& OutMappedBuffer)
{
	OutMappedBuffer.Reset();
	for (const TPair<FName, float>& MappedCurve : InMappedCurves)
	{
		OutMappedBuffer.SetValue(MappedCurve.Key.ToString(), static_cast<double>(MappedCurve.Value));
	}

	// The mapped buffer records what the definition produced, which is curve-shaped regardless of how
	// the source pose was captured. Provider reflects the OUTPUT's form, not the input's origin.
	OutMappedBuffer.Provider = ERigMapperPoseCaptureProvider::Curves;
	OutMappedBuffer.CapturedAtUtc = FDateTime::UtcNow();
}
