// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlendSpaceController.h"

#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AimOffsetBlendSpace1D.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/BlendSpace1D.h"
#include "Animation/Skeleton.h"
#include "Editor.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Logging/LogMacros.h"
#include "Logging/MessageLog.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "MessageLogModule.h"
#include "Modules/ModuleManager.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlendSpaceController)

#define LOCTEXT_NAMESPACE "BlendSpaceController"

DEFINE_LOG_CATEGORY_STATIC(LogBlendSpaceController, Log, All);

#define BLENDSPACE_OPERATION(Function) const TGuardValue<FName> OperationGuard(CurrentOperation, GET_FUNCTION_NAME_CHECKED(UBlendSpaceController, Function))

thread_local FName UBlendSpaceController::CurrentOperation;

namespace UE::Anim::BlendSpaceController::Python
{
	// Share one log listing across animation assets.
	static const FName PythonLogName(TEXT("AnimationScriptingLog"));

	static FString Literal(const bool bValue)
	{
		return bValue ? TEXT("True") : TEXT("False");
	}

	static FString Literal(const int32 Value)
	{
		return FString::FromInt(Value);
	}

	// Python has no nan or inf literal; the bare names would raise NameError when the command runs
	static FString NonFiniteLiteral(const double Value)
	{
		return FMath::IsNaN(Value) ? TEXT("float('nan')") : Value > 0.0 ? TEXT("float('inf')") : TEXT("float('-inf')");
	}

	// Enough digits to read the same value back: %g alone keeps six and the mirrored call no longer reproduces the edit
	static FString Literal(const float Value)
	{
		return FMath::IsFinite(Value) ? FString::Printf(TEXT("%.9g"), Value) : NonFiniteLiteral(Value);
	}

	static FString Literal(const double Value)
	{
		return FMath::IsFinite(Value) ? FString::Printf(TEXT("%.17g"), Value) : NonFiniteLiteral(Value);
	}

	static FString Literal(const FString& Value)
	{
		// A line break inside the quotes would end the Python line
		return FString::Printf(TEXT("'%s'"), *Value.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("'"), TEXT("\\'")).Replace(TEXT("\n"), TEXT("\\n")).Replace(TEXT("\r"), TEXT("\\r")).Replace(TEXT("\t"), TEXT("\\t")));
	}

	static FString Literal(const TCHAR* Value)
	{
		return Literal(FString(Value));
	}

	static FString Literal(const FText& Value)
	{
		return Literal(Value.ToString());
	}

	static FString Literal(const FVector& Value)
	{
		return FString::Printf(TEXT("unreal.Vector(%s, %s, %s)"), *Literal(Value.X), *Literal(Value.Y), *Literal(Value.Z));
	}

	/** Use an asset load for assets, an object load (which loads the outer package if needed) otherwise, and None for null. */
	static FString Literal(const UObject* Object)
	{
		if (!Object)
		{
			return TEXT("None");
		}

		if (Object->IsAsset())
		{
			return FString::Printf(TEXT("unreal.load_asset(%s)"), *Literal(Object->GetPathName()));
		}

		return FString::Printf(TEXT("unreal.load_object(None, %s)"), *Literal(Object->GetPathName()));
	}

	static void Print(const FName LogName, const FText& PageTitle, const FString& Command)
	{
		// Keep commands with the same title on one script page.
		FMessageLog Log(LogName);
		Log.SetCurrentPage(PageTitle);
		Log.Info(FText::FromString(Command));
	}

	static FString PythonLiteral(const FBlendParameter& Parameter)
	{
		return FString::Printf(TEXT("unreal.BlendParameter(display_name=%s, min=%s, max=%s, grid_num=%s, snap_to_grid=%s, wrap_input=%s)"),
			*Literal(Parameter.DisplayName), *Literal(Parameter.Min), *Literal(Parameter.Max), *Literal(Parameter.GridNum), *Literal(Parameter.bSnapToGrid), *Literal(Parameter.bWrapInput));
	}

	static FString PythonLiteral(const FBlendSample& Sample)
	{
		return FString::Printf(TEXT("unreal.BlendSample(animation=%s, sample_value=%s, rate_scale=%s, mirror=%s, use_single_frame_for_blending=%s, frame_index_to_sample=%s)"),
			*Literal(static_cast<const UObject*>(Sample.Animation)), *Literal(Sample.SampleValue), *Literal(Sample.RateScale), *Literal(Sample.bMirror), *Literal(Sample.bUseSingleFrameForBlending), *Literal(Sample.FrameIndexToSample));
	}
}

UBlendSpaceController* UBlendSpaceController::Get(UBlendSpace* InBlendSpace)
{
	// Reject CDO, archetypes and a null blendspace
	if (!InBlendSpace || InBlendSpace->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		return nullptr;
	}

	UBlendSpaceController* Controller = Cast<UBlendSpaceController>(InBlendSpace->Controller);
	if (!Controller)
	{
		Controller = NewObject<UBlendSpaceController>(InBlendSpace, NAME_None, RF_Transient);
		Controller->BlendSpace = InBlendSpace;
		InBlendSpace->Controller = Controller;
	}

	return Controller;
}

UBlendSpace* UBlendSpaceController::GetBlendSpace() const
{
	return BlendSpace;
}

UBlendSpaceController::FScopedOperation::FScopedOperation(UBlendSpaceController& InController, const FText& Description, const bool bSetupUndoRedo)
	: Controller(InController)
{
	Controller.BeginScope(Description, bSetupUndoRedo);
}

UBlendSpaceController::FScopedOperation::~FScopedOperation()
{
	Controller.EndScope();
}

int32 UBlendSpaceController::AddSample(const FBlendSample& Sample, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(AddSample);

	if (!ValidateNewSample(Sample.Animation, Sample.SampleValue) || !ValidateRateScale(Sample.RateScale))
	{
		return INDEX_NONE;
	}

	if (Sample.bUseSingleFrameForBlending && !UBlendSpace::IsSingleFrameBlendingIndexInBounds(Sample))
	{
		Reject(TEXT("BLENDSPACE-0009"), FString::Printf(TEXT("frame %d lies outside the animation of the new sample"), Sample.FrameIndexToSample));
		return INDEX_NONE;
	}

	FScopedOperation Operation(*this, LOCTEXT("AddSample", "Adding Blendspace Sample"), bSetupUndoRedo);
	BlendSpace->Modify();

	UAnimSequence* StoredAnimation = BlendSpace->IsAnimGraphBlendSpace() ? nullptr : Sample.Animation.Get();
	const int32 NewSampleIndex = BlendSpace->SampleData.Add(FBlendSample(StoredAnimation, Sample.SampleValue, true, true));
	BlendSpace->UpdatePreviewBasePose();

	FBlendSample& Added = BlendSpace->SampleData[NewSampleIndex];
	Added.RateScale = Sample.RateScale;
	Added.bMirror = Sample.bMirror;
	Added.bUseSingleFrameForBlending = Sample.bUseSingleFrameForBlending;
	Added.FrameIndexToSample = Sample.FrameIndexToSample;
	Added.bIncludeInAnalyseAll = Sample.bIncludeInAnalyseAll;

	FBlendSpaceSampleAddedPayload Payload;
	Payload.SampleIndex = NewSampleIndex;
	Payload.Animation = Sample.Animation;
	BlendSpace->NotifyModified(EBlendSpaceNotifyType::SampleAdded, Payload);

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("add_sample(%s)"), *PythonLiteral(Sample)));
	}

	return NewSampleIndex;
}

int32 UBlendSpaceController::AddAnimationSample(const UAnimSequence* Animation, const FVector SampleValue, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	FBlendSample Sample;
	Sample.Animation = const_cast<UAnimSequence*>(Animation);
	Sample.SampleValue = SampleValue;

	const int32 NewSampleIndex = AddSample(Sample, bSetupUndoRedo, false);
	if (NewSampleIndex != INDEX_NONE && bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("add_animation_sample(%s, %s)"), *Literal(Animation), *Literal(SampleValue)));
	}

	return NewSampleIndex;
}

int32 UBlendSpaceController::DuplicateSample(const int32 SampleIndex, const FVector NewSampleValue, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(DuplicateSample);

	if (!ValidateBlendSpace())
	{
		return INDEX_NONE;
	}

	if (!BlendSpace->IsValidBlendSampleIndex(SampleIndex))
	{
		Reject(nullptr, FString::Printf(TEXT("sample %d does not exist"), SampleIndex));
		return INDEX_NONE;
	}

	// Validate the copy before the engine dereferences its animation.
	const FBlendSample Source = BlendSpace->GetBlendSample(SampleIndex);
	if (!ValidateAxesUsable(INDEX_NONE) || !ValidateAnimationForSample(Source.Animation, true) || !ValidateSampleValue(NewSampleValue, INDEX_NONE))
	{
		return INDEX_NONE;
	}

	// Keep source settings; reject an invalid rate and reset an invalid single frame index.
	if (!ValidateRateScale(Source.RateScale))
	{
		return INDEX_NONE;
	}
	const bool bResetFrameIndex = Source.bUseSingleFrameForBlending && !UBlendSpace::IsSingleFrameBlendingIndexInBounds(Source);

	FScopedOperation Operation(*this, LOCTEXT("DuplicateSample", "Duplicating Blendspace Sample"), bSetupUndoRedo);
	BlendSpace->Modify();

	UAnimSequence* StoredAnimation = BlendSpace->IsAnimGraphBlendSpace() ? nullptr : Source.Animation.Get();
	const int32 NewSampleIndex = BlendSpace->SampleData.Add(FBlendSample(StoredAnimation, NewSampleValue, true, true));
	BlendSpace->UpdatePreviewBasePose();

	FBlendSample& Duplicate = BlendSpace->SampleData[NewSampleIndex];
	Duplicate.RateScale = Source.RateScale;
	Duplicate.bUseSingleFrameForBlending = Source.bUseSingleFrameForBlending;
	Duplicate.FrameIndexToSample = bResetFrameIndex ? 0 : Source.FrameIndexToSample;
	Duplicate.bMirror = Source.bMirror;
	Duplicate.bIncludeInAnalyseAll = Source.bIncludeInAnalyseAll;

	if (bResetFrameIndex)
	{
		Warn(TEXT("BLENDSPACE-0009"), FString::Printf(TEXT("sample %d holds frame %d, which its animation does not have; the copy's frame index was reset to 0"), SampleIndex, Source.FrameIndexToSample));
	}

	FBlendSpaceSampleAddedPayload Payload;
	Payload.SampleIndex = NewSampleIndex;
	Payload.Animation = Source.Animation;
	Payload.SourceSampleIndex = SampleIndex;
	BlendSpace->NotifyModified(EBlendSpaceNotifyType::SampleAdded, Payload);

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("duplicate_sample(%d, %s)"), SampleIndex, *Literal(NewSampleValue)));
	}

	return NewSampleIndex;
}

bool UBlendSpaceController::MoveSample(const int32 SampleIndex, const FVector NewSampleValue, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(MoveSample);

	if (!ValidateBlendSpace())
	{
		return false;
	}

	if (!BlendSpace->IsValidBlendSampleIndex(SampleIndex))
	{
		return Reject(nullptr, FString::Printf(TEXT("sample %d does not exist"), SampleIndex));
	}

	if (!ValidateAxesUsable(INDEX_NONE) || !ValidateSampleValue(NewSampleValue, SampleIndex))
	{
		return false;
	}

	if (!UBlendSpace::IsSingleFrameBlendingIndexInBounds(BlendSpace->GetBlendSample(SampleIndex)))
	{
		return Reject(TEXT("BLENDSPACE-0009"), FString::Printf(TEXT("sample %d holds frame %d, which its animation does not have; fix the frame index before moving it"), SampleIndex, BlendSpace->GetBlendSample(SampleIndex).FrameIndexToSample));
	}

	FScopedOperation Operation(*this, LOCTEXT("MoveSample", "Moving Blendspace Sample"), bSetupUndoRedo);
	BlendSpace->Modify();

	BlendSpace->SampleData[SampleIndex].SampleValue = NewSampleValue;
	BlendSpace->SampleData[SampleIndex].bIsValid = true;

	FBlendSpaceSamplePayload Payload;
	Payload.SampleIndex = SampleIndex;
	BlendSpace->NotifyModified(EBlendSpaceNotifyType::SampleMoved, Payload);

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("move_sample(%d, %s)"), SampleIndex, *Literal(NewSampleValue)));
	}

	return true;
}

bool UBlendSpaceController::RemoveSample(const int32 SampleIndex, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(RemoveSample);

	if (!ValidateBlendSpace())
	{
		return false;
	}

	if (!BlendSpace->IsValidBlendSampleIndex(SampleIndex))
	{
		return Reject(nullptr, FString::Printf(TEXT("sample %d does not exist"), SampleIndex));
	}

	if (!ValidateAxesUsable(INDEX_NONE))
	{
		return false;
	}

	FScopedOperation Operation(*this, LOCTEXT("RemoveSample", "Removing Blendspace Sample"), bSetupUndoRedo);
	BlendSpace->Modify();

	BlendSpace->SampleData.RemoveAtSwap(SampleIndex);
	BlendSpace->UpdatePreviewBasePose();

	FBlendSpaceSamplePayload Payload;
	Payload.SampleIndex = SampleIndex;
	BlendSpace->NotifyModified(EBlendSpaceNotifyType::SampleRemoved, Payload);

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("remove_sample(%d)"), SampleIndex));
	}

	return true;
}

bool UBlendSpaceController::ReplaceSampleAnimation(const int32 SampleIndex, const UAnimSequence* Animation, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(ReplaceSampleAnimation);

	if (!ValidateBlendSpace())
	{
		return false;
	}

	if (!BlendSpace->IsValidBlendSampleIndex(SampleIndex))
	{
		return Reject(nullptr, FString::Printf(TEXT("sample %d does not exist"), SampleIndex));
	}

	// Check the new animation against the other samples before replacing it.
	if (!ValidateAxesUsable(INDEX_NONE) || !ValidateAnimationForSample(Animation, true, SampleIndex))
	{
		return false;
	}

	// A graph node rebuilds the sample graph around the new animation, so a replacement without one has nothing to build
	if (!Animation)
	{
		return Reject(TEXT("BLENDSPACE-0008"), FString::Printf(TEXT("sample %d: a replacement needs an animation"), SampleIndex));
	}

	// Reset a single frame index that the new animation lacks, then report the repair.
	FBlendSample Candidate = BlendSpace->GetBlendSample(SampleIndex);
	Candidate.Animation = const_cast<UAnimSequence*>(Animation);
	const bool bResetFrameIndex = Candidate.bUseSingleFrameForBlending && !UBlendSpace::IsSingleFrameBlendingIndexInBounds(Candidate);
	const int32 HeldFrameIndex = Candidate.FrameIndexToSample;

	FScopedOperation Operation(*this, LOCTEXT("ReplaceSample", "Replacing Blendspace Sample"), bSetupUndoRedo);
	BlendSpace->Modify();

	if (!BlendSpace->IsAnimGraphBlendSpace())
	{
		BlendSpace->SampleData[SampleIndex].Animation = const_cast<UAnimSequence*>(Animation);
		BlendSpace->UpdatePreviewBasePose();
	}

	if (bResetFrameIndex)
	{
		BlendSpace->SampleData[SampleIndex].FrameIndexToSample = 0;
		Warn(TEXT("BLENDSPACE-0009"), FString::Printf(TEXT("sample %d held frame %d, which %ls does not have; the frame index was reset to 0"), SampleIndex, HeldFrameIndex, *GetPathNameSafe(Animation)));
	}

	FBlendSpaceSampleReplacedPayload Payload;
	Payload.SampleIndex = SampleIndex;
	Payload.Animation = Candidate.Animation;
	BlendSpace->NotifyModified(EBlendSpaceNotifyType::SampleReplaced, Payload);

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("replace_sample_animation(%d, %s)"), SampleIndex, *Literal(Animation)));
	}

	return true;
}

bool UBlendSpaceController::UpdateSample(const int32 SampleIndex, const FBlendSample& Sample, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(UpdateSample);

	if (!ValidateBlendSpace())
	{
		return false;
	}

	if (!BlendSpace->IsValidBlendSampleIndex(SampleIndex))
	{
		return Reject(nullptr, FString::Printf(TEXT("sample %d does not exist"), SampleIndex));
	}

	// The gates of a replacement and a move, against the other samples: the one being written is the one that may change
	if (!ValidateAxesUsable(INDEX_NONE) || !ValidateAnimationForSample(Sample.Animation, true, SampleIndex) || !ValidateSampleValue(Sample.SampleValue, SampleIndex) || !ValidateRateScale(Sample.RateScale))
	{
		return false;
	}

	// A graph node's samples play their sample graphs, so an animation there would be stored and never played
	if (BlendSpace->IsAnimGraphBlendSpace() && Sample.Animation)
	{
		return Reject(nullptr, FString::Printf(TEXT("sample %d plays its sample graph and takes no animation; replace_sample_animation rebuilds that graph"), SampleIndex));
	}

	// The held frame is checked against the animation written with it, only while it is held
	if (Sample.bUseSingleFrameForBlending && !UBlendSpace::IsSingleFrameBlendingIndexInBounds(Sample))
	{
		return Reject(TEXT("BLENDSPACE-0009"), FString::Printf(TEXT("frame %d lies outside the animation of sample %d"), Sample.FrameIndexToSample, SampleIndex));
	}

	FScopedOperation Operation(*this, LOCTEXT("UpdateSample", "Updating Blendspace Sample"), bSetupUndoRedo);
	BlendSpace->Modify();

	// Everything the caller may set; the validity flag and the marker counter are the validation pass's and stay as they are
	FBlendSample& Stored = BlendSpace->SampleData[SampleIndex];
	if (!BlendSpace->IsAnimGraphBlendSpace() && Stored.Animation != Sample.Animation)
	{
		Stored.Animation = Sample.Animation;
		BlendSpace->UpdatePreviewBasePose();
	}
	Stored.SampleValue = Sample.SampleValue;
	Stored.RateScale = Sample.RateScale;
	Stored.bMirror = Sample.bMirror;
	Stored.bUseSingleFrameForBlending = Sample.bUseSingleFrameForBlending;
	Stored.FrameIndexToSample = Sample.FrameIndexToSample;
	Stored.bIncludeInAnalyseAll = Sample.bIncludeInAnalyseAll;

	FBlendSpaceSamplePayload Payload;
	Payload.SampleIndex = SampleIndex;
	BlendSpace->NotifyModified(EBlendSpaceNotifyType::SampleUpdated, Payload);

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("update_sample(%d, %s)"), SampleIndex, *PythonLiteral(Sample)));
	}

	return true;
}

bool UBlendSpaceController::SetAxisParameter(const int32 AxisIndex, const FBlendParameter& Parameter, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(SetAxisParameter);

	if (!ValidateBlendSpace())
	{
		return false;
	}

	if (AxisIndex < 0 || AxisIndex >= UE_ARRAY_COUNT(BlendSpace->BlendParameters))
	{
		return Reject(nullptr, FString::Printf(TEXT("axis %d does not exist"), AxisIndex));
	}

	// Validate one axis at a time; defer the rebuild until every axis is usable.
	if (!ValidateAxis(AxisIndex, Parameter))
	{
		return false;
	}

	// Move samples before a narrower range can reject them.
	if (AxisIndex < BlendSpace->GetNumAxes())
	{
		for (int32 SampleIndex = 0; SampleIndex < BlendSpace->GetNumberOfBlendSamples(); ++SampleIndex)
		{
			const double Value = BlendSpace->GetBlendSample(SampleIndex).SampleValue[AxisIndex];
			if (Value < Parameter.Min || Value > Parameter.Max)
			{
				return Reject(TEXT("BLENDSPACE-0003"), FString::Printf(TEXT("sample %d at %g would lie outside the new range [%g, %g] of axis %d; move the samples first"), SampleIndex, Value, Parameter.Min, Parameter.Max, AxisIndex));
			}
		}
	}

	const FBlendParameter StoredAxis = BlendSpace->BlendParameters[AxisIndex];
	const bool bGridChanged = StoredAxis.Min != Parameter.Min || StoredAxis.Max != Parameter.Max || StoredAxis.GridNum != Parameter.GridNum || StoredAxis.bSnapToGrid != Parameter.bSnapToGrid;

	// The snap leaves a sample where it is when another sample takes its grid point
	if (bGridChanged && Parameter.bSnapToGrid && AxisIndex < BlendSpace->GetNumAxes())
	{
		TArray<FVector> SnappedValues;
		BlendSpace->BlendParameters[AxisIndex] = Parameter;
		BlendSpace->GetSnappedSampleValues(SnappedValues);
		BlendSpace->BlendParameters[AxisIndex] = StoredAxis;

		const float GridSize = Parameter.GetGridSize();
		for (int32 SampleIndex = 0; SampleIndex < SnappedValues.Num(); ++SampleIndex)
		{
			const double Steps = (SnappedValues[SampleIndex][AxisIndex] - Parameter.Min) / GridSize;
			if (!FMath::IsNearlyEqual(Steps, FMath::RoundToDouble(Steps), 1.0e-3))
			{
				return Reject(TEXT("BLENDSPACE-0021"), FString::Printf(TEXT("sample %d at %g would not reach a grid point of axis %d (step %g), as another sample takes its grid point; move or remove the samples first"), SampleIndex, SnappedValues[SampleIndex][AxisIndex], AxisIndex, GridSize));
			}
		}
	}

	FScopedOperation Operation(*this, LOCTEXT("SetAxisParameter", "Setting Blendspace Axis"), bSetupUndoRedo);
	BlendSpace->Modify();

	BlendSpace->BlendParameters[AxisIndex] = Parameter;

	// Snap after a whole-axis edit; single-field edits snap through the property handler.
	if (bGridChanged && Parameter.bSnapToGrid)
	{
		BlendSpace->SnapSamplesToClosestGridPoint();
	}

	FBlendSpaceAxisPayload Payload;
	Payload.AxisIndex = AxisIndex;
	BlendSpace->NotifyModified(EBlendSpaceNotifyType::AxisChanged, Payload);

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_axis_parameter(%d, %s)"), AxisIndex, *PythonLiteral(Parameter)));
	}

	return true;
}

bool UBlendSpaceController::ClearSamples(const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	using namespace UE::Anim::BlendSpaceController::Python;

	BLENDSPACE_OPERATION(ClearSamples);

	if (!ValidateBlendSpace())
	{
		return false;
	}

	if (BlendSpace->GetNumberOfBlendSamples() == 0)
	{
		return true;
	}

	FScopedOperation Operation(*this, LOCTEXT("ClearSamples", "Clearing Blendspace Samples"), bSetupUndoRedo);
	BlendSpace->Modify();
	BlendSpace->SampleData.Empty();
	BlendSpace->UpdatePreviewBasePose();

	BlendSpace->NotifyModified(EBlendSpaceNotifyType::SampleRemoved, FBlendSpaceSamplePayload());

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(TEXT("clear_samples()"));
	}

	return true;
}

void UBlendSpaceController::BeginScope(const FText& Description, const bool bSetupUndoRedo)
{
	if (ScopeDepth++ > 0)
	{
		return;
	}

	// A bracket spans calls, so a scope-bound transaction cannot own it.
	if (bSetupUndoRedo && GEditor && GEditor->CanTransact())
	{
		ScopeTransactionIndex = GEditor->BeginTransaction(TEXT("BlendSpaceController"), Description, BlendSpace);
		BlendSpace->Modify();
	}
}

void UBlendSpaceController::EndScope()
{
	if (--ScopeDepth > 0)
	{
		return;
	}

	if (ScopeTransactionIndex != INDEX_NONE)
	{
		GEditor->EndTransaction();
		ScopeTransactionIndex = INDEX_NONE;
	}
}

void UBlendSpaceController::OpenBracket(const FText Description, const bool bSetupUndoRedo, const bool bPrintPythonCommand)
{
	BLENDSPACE_OPERATION(OpenBracket);

	if (!ValidateBlendSpace())
	{
		return;
	}

	// Only the outermost bracket broadcasts: a nested one rides on its transaction and its pair
	const bool bOutermost = ScopeDepth == 0;
	BeginScope(Description, bSetupUndoRedo);
	if (bOutermost)
	{
		BlendSpace->NotifyModified(EBlendSpaceNotifyType::BracketOpened);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("open_bracket(%s)"), *UE::Anim::BlendSpaceController::Python::Literal(Description)));
	}
}

void UBlendSpaceController::CloseBracket(const bool bPrintPythonCommand)
{
	BLENDSPACE_OPERATION(CloseBracket);

	if (!ValidateBlendSpace())
	{
		return;
	}

	if (ScopeDepth == 0)
	{
		UE_LOGF(LogBlendSpaceController, Warning, "%ls: CloseBracket without an open bracket", *BlendSpace->GetPathName());
		return;
	}

	EndScope();
	if (ScopeDepth == 0)
	{
		BlendSpace->NotifyModified(EBlendSpaceNotifyType::BracketClosed);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(TEXT("close_bracket()"));
	}
}

UBlendSpaceController::FScopedBracket::FScopedBracket(UBlendSpaceController& InController, const FText& Description, const bool bSetupUndoRedo)
	: Controller(InController)
{
	Controller.OpenBracket(Description, bSetupUndoRedo);
}

UBlendSpaceController::FScopedBracket::~FScopedBracket()
{
	Controller.CloseBracket();
}

bool UBlendSpaceController::Reject(const TCHAR* RuleId, const FString& Detail) const
{
	// A controller a script constructed has no blend space to name
	const FString Subject = BlendSpace ? BlendSpace->GetPathName() : GetPathName();
	const FString Message = RuleId
		? FString::Printf(TEXT("%s: %s: %s: %s"), *CurrentOperation.ToString(), RuleId, *Subject, *Detail)
		: FString::Printf(TEXT("%s: %s: %s"), *CurrentOperation.ToString(), *Subject, *Detail);
	UE_LOGF(LogBlendSpaceController, Warning, "%ls", *Message);

	// A script sees the refusal as an exception: the raise reaches the frame a reflected call runs in (Python's invoke captures it and throws).
	// A direct C++ call has no frame, so it gets the log line and the return value only
	UKismetSystemLibrary::RaiseScriptError(Message);

	return false;
}

void UBlendSpaceController::Warn(const TCHAR* RuleId, const FString& Detail) const
{
	UE_LOGF(LogBlendSpaceController, Warning, "%ls: %ls: %ls: %ls", *CurrentOperation.ToString(), RuleId, *BlendSpace->GetPathName(), *Detail);
}

bool UBlendSpaceController::ValidateNewSample(const UAnimSequence* Animation, const FVector& SampleValue) const
{
	// In this order: the later gates read the blend space and its axes
	return ValidateBlendSpace()
		&& ValidateAxesUsable(INDEX_NONE)
		&& ValidateAnimationForSample(Animation, true, INDEX_NONE)
		&& ValidateSampleValue(SampleValue, INDEX_NONE);
}

bool UBlendSpaceController::ValidateBlendSpace() const
{
	if (!BlendSpace)
	{
		return Reject(nullptr, TEXT("no blend space: obtain the controller through UBlendSpaceScriptingLibrary::GetController (blend_space.get_controller())"));
	}

	return true;
}

bool UBlendSpaceController::ValidateAnimationForSample(const UAnimSequence* Animation, const bool bAgainstExistingSamples, const int32 ExcludeSampleIndex) const
{
	FText Reason;
	if (const TCHAR* RuleId = CanAddAnimation_Internal(*BlendSpace, Animation, bAgainstExistingSamples, ExcludeSampleIndex, Reason))
	{
		return Reject(RuleId, FString::Printf(TEXT("%ls: %ls"), *GetPathNameSafe(Animation), *Reason.ToString()));
	}

	return true;
}

bool UBlendSpaceController::CanAddAnimation(const UBlendSpace& InBlendSpace, const UAnimSequence* Animation, FText& OutReason, const int32 ReplacedSampleIndex)
{
	return CanAddAnimation_Internal(InBlendSpace, Animation, true, ReplacedSampleIndex, OutReason) == nullptr;
}

const TCHAR* UBlendSpaceController::CanAddAnimation_Internal(const UBlendSpace& InBlendSpace, const UAnimSequence* Animation, const bool bAgainstExistingSamples, const int32 ExcludeSampleIndex, FText& OutReason)
{
	// Embedded blend spaces (graph nodes) hold poses, not sequences; an animation for a sample graph is constrained to the anim-bp's target skeleton
	if (InBlendSpace.IsAnimGraphBlendSpace())
	{
		const USkeleton* TargetSkeleton = InBlendSpace.GetTypedOuter<UAnimBlueprint>()->TargetSkeleton.Get();
		if (Animation && TargetSkeleton && !TargetSkeleton->IsCompatibleForEditor(Animation->GetSkeleton()))
		{
			OutReason = LOCTEXT("AnimationIncompatibleWithSkeleton", "Animation is incompatible with the skeleton");
			return TEXT("BLENDSPACE-0102");
		}

		return nullptr;
	}

	if (!Animation)
	{
		OutReason = LOCTEXT("SampleNeedsAnimation", "A sample needs an animation");
		return TEXT("BLENDSPACE-0008");
	}

	// The editor preference can accept an incompatible skeleton.
	if (!InBlendSpace.IsAnimationCompatibleWithSkeleton(Animation))
	{
		OutReason = LOCTEXT("AnimationIncompatibleWithSkeleton", "Animation is incompatible with the skeleton");
		return TEXT("BLENDSPACE-0102");
	}

	// Check both aim offset dimensions because neither class derives from the other.
	const bool bAimOffset = InBlendSpace.IsA<UAimOffsetBlendSpace>() || InBlendSpace.IsA<UAimOffsetBlendSpace1D>();
	const TCHAR* AdditiveRuleId = bAimOffset ? TEXT("BLENDSPACE-0010") : TEXT("BLENDSPACE-0013");

	if (!InBlendSpace.IsValidAdditiveType(Animation->AdditiveAnimType))
	{
		OutReason = LOCTEXT("InvalidAdditiveAnimationType", "The additive type of the animation does not fit this blend space");
		return AdditiveRuleId;
	}

	// Check every existing sample when no sample will be replaced.
	if (bAgainstExistingSamples && ExcludeSampleIndex == INDEX_NONE)
	{
		if (InBlendSpace.GetNumberOfBlendSamples() > 0 && !InBlendSpace.DoesAnimationMatchExistingSamples(Animation))
		{
			OutReason = LOCTEXT("AdditiveTypeDoesNotMatchSamples", "The additive type of the animation differs from the existing samples");
			return AdditiveRuleId;
		}
	}
	// The other samples, not the one a replacement overwrites: otherwise the one repair a mixed set needs is refused
	else if (bAgainstExistingSamples)
	{
		bool bAnyOtherSample = false;
		bool bMatchesAnotherSample = false;
		const TArray<FBlendSample>& Samples = InBlendSpace.GetBlendSamples();
		for (int32 SampleIndex = 0; SampleIndex < Samples.Num(); ++SampleIndex)
		{
			const UAnimSequence* Other = Samples[SampleIndex].Animation;
			if (SampleIndex == ExcludeSampleIndex || !Other)
			{
				continue;
			}

			bAnyOtherSample = true;
			bMatchesAnotherSample |= Other->AdditiveAnimType == Animation->AdditiveAnimType;
		}

		if (bAnyOtherSample && !bMatchesAnotherSample)
		{
			OutReason = LOCTEXT("AdditiveTypeDoesNotMatchSamples", "The additive type of the animation differs from the existing samples");
			return AdditiveRuleId;
		}
	}

	return nullptr;
}

bool UBlendSpaceController::ValidateSampleValue(const FVector& SampleValue, const int32 OriginalIndex) const
{
	if (SampleValue.ContainsNaN())
	{
		return Reject(TEXT("BLENDSPACE-0003"), TEXT("the sample value is not finite"));
	}

	// Reject values on hidden axes because runtime lookup ignores them.
	const int32 NumShownAxes = BlendSpace->GetNumAxes();
	for (int32 Axis = NumShownAxes; Axis < 3; ++Axis)
	{
		if (SampleValue[Axis] != 0.0)
		{
			return Reject(TEXT("BLENDSPACE-0005"), FString::Printf(TEXT("%ls has a value on axis %d, which this blend space does not show"), *SampleValue.ToString(), Axis));
		}
	}

	// Keep samples inside the current axis range; change the axis first.
	for (int32 Axis = 0; Axis < NumShownAxes; ++Axis)
	{
		const FBlendParameter& Parameter = BlendSpace->GetBlendParameter(Axis);
		if (SampleValue[Axis] < Parameter.Min || SampleValue[Axis] > Parameter.Max)
		{
			return Reject(TEXT("BLENDSPACE-0003"), FString::Printf(TEXT("%ls lies outside axis %d [%g, %g]; set the axis range first"), *SampleValue.ToString(), Axis, Parameter.Min, Parameter.Max));
		}
	}

	// Place samples on grid points to keep authored positions stable.
	for (int32 Axis = 0; Axis < NumShownAxes; ++Axis)
	{
		const FBlendParameter& Parameter = BlendSpace->GetBlendParameter(Axis);
		const float GridSize = Parameter.GetGridSize();
		if ((BlendSpace->bInterpolateUsingGrid || Parameter.bSnapToGrid) && FMath::IsFinite(GridSize) && GridSize > 0.0f)
		{
			const double Steps = (SampleValue[Axis] - Parameter.Min) / GridSize;
			if (FMath::IsNearlyEqual(Steps, FMath::RoundToDouble(Steps), 1.0e-3))
			{
				continue;
			}

			if (BlendSpace->bInterpolateUsingGrid)
			{
				return Reject(TEXT("BLENDSPACE-0025"), FString::Printf(TEXT("%ls is not on a grid point of axis %d (step %g) and the blend space interpolates on its grid; place it on a grid point or turn grid interpolation off"), *SampleValue.ToString(), Axis, GridSize));
			}

			return Reject(TEXT("BLENDSPACE-0021"), FString::Printf(TEXT("%ls is not on a grid point of axis %d (step %g), which snaps to its grid; place it on a grid point or turn snapping off"), *SampleValue.ToString(), Axis, GridSize));
		}
	}

	if (BlendSpace->IsTooCloseToExistingSamplePoint(SampleValue, OriginalIndex))
	{
		return Reject(TEXT("BLENDSPACE-0004"), FString::Printf(TEXT("%ls coincides with an existing sample"), *SampleValue.ToString()));
	}

	return true;
}

bool UBlendSpaceController::ValidateRateScale(const float RateScale) const
{
	const FProperty* RateScaleProperty = FBlendSample::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FBlendSample, RateScale));
	const float ClampMin = RateScaleProperty->GetFloatMetaData(TEXT("ClampMin"));
	const float ClampMax = RateScaleProperty->GetFloatMetaData(TEXT("ClampMax"));
	if (!FMath::IsFinite(RateScale) || RateScale < ClampMin || RateScale > ClampMax)
	{
		// Enough digits that 64.00001 does not read as 64 lying outside [0.01, 64]
		return Reject(TEXT("BLENDSPACE-0011"), FString::Printf(TEXT("rate scale %.9g lies outside [%g, %g]"), RateScale, ClampMin, ClampMax));
	}

	return true;
}

bool UBlendSpaceController::ValidateAxesUsable(const int32 AxisBeingSet) const
{
	// Scripted property writes can leave any axis unusable; reject a rebuild until each axis is valid.
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (Axis != AxisBeingSet && !ValidateAxis(Axis, BlendSpace->GetBlendParameter(Axis)))
		{
			return false;
		}
	}

	return true;
}

bool UBlendSpaceController::ValidateAxis(const int32 AxisIndex, const FBlendParameter& Parameter) const
{
	if (Parameter.GridNum < 1)
	{
		return Reject(TEXT("BLENDSPACE-0014"), FString::Printf(TEXT("axis %d: %d grid divisions"), AxisIndex, Parameter.GridNum));
	}

	if (Parameter.GridNum > FBlendParameter::MaxGridNum)
	{
		return Reject(TEXT("BLENDSPACE-0015"), FString::Printf(TEXT("axis %d: %d grid divisions, above the %d the grid can hold"), AxisIndex, Parameter.GridNum, FBlendParameter::MaxGridNum));
	}

	// Reject non-finite ranges before snapping can corrupt sample positions.
	if (!FMath::IsFinite(Parameter.Min) || !FMath::IsFinite(Parameter.Max) || !FMath::IsFinite(Parameter.Max - Parameter.Min))
	{
		return Reject(TEXT("BLENDSPACE-0017"), FString::Printf(TEXT("axis %d: the range [%g, %g] has bounds or a width that are not finite"), AxisIndex, Parameter.Min, Parameter.Max));
	}

	if (Parameter.Max <= Parameter.Min)
	{
		return Reject(TEXT("BLENDSPACE-0018"), FString::Printf(TEXT("axis %d: the range [%g, %g] is empty or inverted"), AxisIndex, Parameter.Min, Parameter.Max));
	}

	// A grid cell below float resolution at the range's magnitude never moves a bound: the range is collapsed for this grid
	if (Parameter.Min + (Parameter.Max - Parameter.Min) / Parameter.GridNum <= Parameter.Min)
	{
		return Reject(TEXT("BLENDSPACE-0019"), FString::Printf(TEXT("axis %d: %d grid divisions collapse the range [%.9g, %.9g] at float precision"), AxisIndex, Parameter.GridNum, Parameter.Min, Parameter.Max));
	}

	return true;
}

void UBlendSpaceController::PrintPythonCommand(const FString& Command) const
{
	using namespace UE::Anim::BlendSpaceController::Python;

	// Registered on first use, so the Message Log shows the listing under its label
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	if (!MessageLogModule.IsRegisteredLogListing(PythonLogName))
	{
		MessageLogModule.RegisterLogListing(PythonLogName, LOCTEXT("AnimationScriptingLog", "Animation Scripting"));
	}

	Print(PythonLogName, FText::FromString(BlendSpace->GetPathName()), FString::Printf(TEXT("%s.get_controller().%s"), *Literal(static_cast<const UObject*>(BlendSpace)), *Command));
}

#undef BLENDSPACE_OPERATION
#undef LOCTEXT_NAMESPACE
