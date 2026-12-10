// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customization/BlendParameterDetails.h"

#include "IDetailsView.h"
#include "PropertyHandle.h"
#include "IDetailChildrenBuilder.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Notifications/SPopUpErrorText.h"
#include "DetailLayoutBuilder.h"
#include "Widgets/SBoxPanel.h"
#include "DetailWidgetRow.h"
#include "Animation/BlendSpace.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"


#define LOCTEXT_NAMESPACE "BlendParameterDetails"

void FBlendParameterDetails::CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, class IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	uint32 NumChildren;
	StructPropertyHandle->GetNumChildren(NumChildren);

	GridNumProperty = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FBlendParameter, GridNum));
	SnapToGridProperty = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FBlendParameter, bSnapToGrid));

	GetBound(EAxisBound::Min).Property = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FBlendParameter, Min));
	GetBound(EAxisBound::Max).Property = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FBlendParameter, Max));

	TArray<UObject*> OuterObjects;
	StructPropertyHandle->GetOuterObjects(OuterObjects);
	BlendSpace = OuterObjects.Num() == 1 ? Cast<UBlendSpace>(OuterObjects[0]) : nullptr;
	AxisIndex = StructPropertyHandle->GetIndexInArray();

	auto AddRangeRow = [this, &ChildBuilder](const EAxisBound Bound)
	{
		FRangeBound& Range = GetBound(Bound);
		const TSharedRef<IPropertyHandle> RangeProperty = Range.Property.ToSharedRef();

		ChildBuilder.AddProperty(RangeProperty)
		.CustomWidget()
		.NameWidget
		[
			RangeProperty->CreatePropertyNameWidget()
		]
		.ValueWidget
		[
			SNew(SWidgetSwitcher)
			.WidgetIndex_Lambda([this]() { return IsSnapToGridEnabled() ? 1 : 0; })
			+ SWidgetSwitcher::Slot()
			[
				SAssignNew(Range.Box, SNumericEntryBox<float>)
				.AllowSpin(false)
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
				.Value(this, &FBlendParameterDetails::GetRangeValue, Bound)
				.OnValueChanged(this, &FBlendParameterDetails::OnRangeNumValueChanged, Bound)
				.OnValueCommitted(this, &FBlendParameterDetails::OnRangeNumValueCommitted, Bound)
			]
			+ SWidgetSwitcher::Slot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SNumericEntryBox<float>)
					.AllowSpin(true)
					.Delta(this, &FBlendParameterDetails::GetGridStep)
					.LinearDeltaSensitivity(25)
					.MinSliderValue(this, &FBlendParameterDetails::GetLowerLimit, Bound)
					.MaxSliderValue(this, &FBlendParameterDetails::GetUpperLimit, Bound)
					.MinValue(this, &FBlendParameterDetails::GetLowerLimit, Bound)
					.MaxValue(this, &FBlendParameterDetails::GetUpperLimit, Bound)
					.ToolTipTextFormat_Lambda([this]() -> TOptional<FTextFormat>
					{
						return FTextFormat(FText::Format(LOCTEXT("GridStepToolTip", "Snap to Grid is on: Min and Max move in steps of {0}. Dragging stops at the outermost sample; type a value to go past it."), FText::AsNumber(GetGridStep())));
					})
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.Value(this, &FBlendParameterDetails::GetRangeValue, Bound)
					.OnValueChanged(this, &FBlendParameterDetails::OnRangeNumValueChanged, Bound)
					.OnValueCommitted(this, &FBlendParameterDetails::OnRangeNumValueCommitted, Bound)
					.OnBeginSliderMovement(this, &FBlendParameterDetails::OnRangeSliderBegin, Bound)
					.OnEndSliderMovement(this, &FBlendParameterDetails::OnRangeSliderEnd, Bound)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f, 0.0f, 0.0f)
				[
					SAssignNew(Range.SampleLimitError, SPopupErrorText)
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			]
		];

		Range.SampleLimitError->SetError(FText::GetEmpty());
	};

	for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
	{
		TSharedRef<IPropertyHandle> ChildHandle = StructPropertyHandle->GetChildHandle(ChildIndex).ToSharedRef();
		const FName ChildName = ChildHandle->GetProperty()->GetFName();

		if (ChildName == GET_MEMBER_NAME_CHECKED(FBlendParameter, Min))
		{
			AddRangeRow(EAxisBound::Min);
		}
		else if (ChildName == GET_MEMBER_NAME_CHECKED(FBlendParameter, Max))
		{
			AddRangeRow(EAxisBound::Max);
		}
		else
		{
			ChildBuilder.AddProperty(ChildHandle);
		}
	}
}

void FBlendParameterDetails::OnRangeNumValueCommitted(float FloatValue, ETextCommit::Type CommitType, const EAxisBound Bound) const
{
	const FRangeBound& Range = GetBound(Bound);

	// Only commit the new value if it is valid
	if (Range.bValidValue)
	{
		const float CommittedValue = Range.SliderValue.Get(FloatValue);
		Range.Property->SetValue(CommittedValue);

		// When snap-to-grid is enabled the axis can only grow by valid grid-steps
		const TOptional<float> StoredValue = GetStoredValue(Bound);
		if (StoredValue.IsSet() && !FMath::IsNearlyEqual(StoredValue.GetValue(), CommittedValue))
		{
			FNotificationInfo Info(FText::Format(LOCTEXT("RangeValueRoundedToGrid", "{0} rounded to {1} to keep the grid step of Snap to Grid"), Range.Property->GetPropertyDisplayName(), FText::AsNumber(StoredValue.GetValue())));
			Info.ExpireDuration = 4.0f;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	}
}

void FBlendParameterDetails::OnRangeNumValueChanged(float FloatValue, const EAxisBound Bound)
{
	FRangeBound& Range = GetBound(Bound);

	// Make sure Max stays bigger than Min (and the other way around)
	const TOptional<float> OtherValue = GetStoredValue(Other(Bound));
	if (OtherValue.IsSet())
	{
		Range.bValidValue = Bound == EAxisBound::Min ? FloatValue < OtherValue.GetValue() : FloatValue > OtherValue.GetValue();
	}

	// The axis only changes when the drag commits
	if (Range.SliderValue.IsSet())
	{
		Range.SliderValue = SnapToGridStep(FloatValue, Bound);

		// The spin box only stops at the one-step limit, so a drag value past the outermost sample means the user is pushing past it
		const TOptional<float> SampleLimit = GetSampleLimit(Bound);
		SetHeldAtSampleLimit(Bound, SampleLimit.IsSet() && (Bound == EAxisBound::Min ? FloatValue > SampleLimit.GetValue() : FloatValue < SampleLimit.GetValue()));
	}
}

void FBlendParameterDetails::OnRangeSliderBegin(const EAxisBound Bound)
{
	GetBound(Bound).SliderValue = GetStoredValue(Bound);
}

void FBlendParameterDetails::OnRangeSliderEnd(float FloatValue, const EAxisBound Bound)
{
	GetBound(Bound).SliderValue.Reset();
	SetHeldAtSampleLimit(Bound, false);
}

void FBlendParameterDetails::SetHeldAtSampleLimit(const EAxisBound Bound, const bool bHeld)
{
	FRangeBound& Range = GetBound(Bound);

	if (Range.bHeldAtSampleLimit != bHeld)
	{
		Range.SampleLimitError->SetError(bHeld ? LOCTEXT("SampleLimitWarning", "Clamped to keep sample(s) within axis range") : FText::GetEmpty());
		Range.bHeldAtSampleLimit = bHeld;
	}
}

TOptional<float> FBlendParameterDetails::GetStepLimit(const EAxisBound Bound) const
{
	// Min stays one grid step below Max and Max one above Min, so the axis cannot collapse
	const TOptional<float> OtherValue = GetStoredValue(Other(Bound));
	if (!OtherValue.IsSet())
	{
		return TOptional<float>();
	}

	return Bound == EAxisBound::Min ? OtherValue.GetValue() - GetGridStep() : OtherValue.GetValue() + GetGridStep();
}

TOptional<float> FBlendParameterDetails::GetSampleLimit(const EAxisBound Bound) const
{
	// Finds the outermost sample on this axis and return its value
	const UBlendSpace* EditedBlendSpace = BlendSpace.Get();
	if (EditedBlendSpace == nullptr || AxisIndex < 0 || AxisIndex >= 3)
	{
		return TOptional<float>();
	}

	TOptional<float> SampleLimit;
	for (const FBlendSample& Sample : EditedBlendSpace->GetBlendSamples())
	{
		const float SampleValue = Sample.SampleValue[AxisIndex];
		SampleLimit = !SampleLimit.IsSet() ? SampleValue : Bound == EAxisBound::Min ? FMath::Min(SampleLimit.GetValue(), SampleValue) : FMath::Max(SampleLimit.GetValue(), SampleValue);
	}

	return SampleLimit;
}

TOptional<float> FBlendParameterDetails::GetLowerLimit(const EAxisBound Bound) const
{
	return Bound == EAxisBound::Max ? GetStepLimit(Bound) : TOptional<float>();
}

TOptional<float> FBlendParameterDetails::GetUpperLimit(const EAxisBound Bound) const
{
	return Bound == EAxisBound::Min ? GetStepLimit(Bound) : TOptional<float>();
}

float FBlendParameterDetails::SnapToGridStep(const float FloatValue, const EAxisBound Bound) const
{
	const float GridStep = GetGridStep();
	const TOptional<float> OtherValue = GetStoredValue(Other(Bound));
	if (GridStep <= 0.0f || !OtherValue.IsSet())
	{
		return FloatValue;
	}

	// Whole steps away from the other bound, which is the value the engine keeps for a snapped axis, and never inside the outermost sample
	const TOptional<float> SampleLimit = GetSampleLimit(Bound);
	const float SampleSteps = SampleLimit.IsSet() ? FMath::CeilToFloat(FMath::Abs(OtherValue.GetValue() - SampleLimit.GetValue()) / GridStep - KINDA_SMALL_NUMBER) : 0.0f;

	// The spin box snaps the drag to steps from zero, which can lie half a step off this grid; a half step rounds toward the other bound
	const float DragSteps = FMath::FloorToFloat(FMath::Abs(FloatValue - OtherValue.GetValue()) / GridStep + 0.5f - KINDA_SMALL_NUMBER);
	const float NumSteps = FMath::Max3(1.0f, SampleSteps, DragSteps);
	return Bound == EAxisBound::Min ? OtherValue.GetValue() - NumSteps * GridStep : OtherValue.GetValue() + NumSteps * GridStep;
}

float FBlendParameterDetails::GetGridStep() const
{
	const TOptional<float> Min = GetStoredValue(EAxisBound::Min);
	const TOptional<float> Max = GetStoredValue(EAxisBound::Max);
	int32 GridNum = 0;
	const bool bValidGrid = Min.IsSet() && Max.IsSet()
		&& GridNumProperty.IsValid() && GridNumProperty->GetValue(GridNum) == FPropertyAccess::Success
		&& GridNum > 0;

	return bValidGrid ? (Max.GetValue() - Min.GetValue()) / GridNum : 0.0f;
}

bool FBlendParameterDetails::IsSnapToGridEnabled() const
{
	bool bSnapToGrid = false;
	return SnapToGridProperty.IsValid() && SnapToGridProperty->GetValue(bSnapToGrid) == FPropertyAccess::Success && bSnapToGrid;
}

TOptional<float> FBlendParameterDetails::GetRangeValue(const EAxisBound Bound) const
{
	const FRangeBound& Range = GetBound(Bound);
	return Range.SliderValue.IsSet() ? Range.SliderValue : GetStoredValue(Bound);
}

TOptional<float> FBlendParameterDetails::GetStoredValue(const EAxisBound Bound) const
{
	const FRangeBound& Range = GetBound(Bound);

	TOptional<float> ReturnValue;
	float RangeValue = 0.0f;
	if (Range.Property.IsValid() && Range.Property->GetValue(RangeValue) == FPropertyAccess::Success)
	{
		ReturnValue = RangeValue;
	}

	return ReturnValue;
}

#undef LOCTEXT_NAMESPACE
