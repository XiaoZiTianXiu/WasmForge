// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"
#include "Widgets/Input/SNumericEntryBox.h"

class IPropertyHandle;
class SPopupErrorText;
class UBlendSpace;

class FBlendParameterDetails : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShareable(new FBlendParameterDetails());
	}

	// IDetailCustomization interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, class FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override {}
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, class IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

private:
	enum class EAxisBound : uint8
	{
		Min,
		Max
	};

	struct FRangeBound
	{
		TSharedPtr<IPropertyHandle> Property;
		TSharedPtr<SNumericEntryBox<float>> Box;
		TSharedPtr<SPopupErrorText> SampleLimitError;
		TOptional<float> SliderValue;
		bool bValidValue = true;
		bool bHeldAtSampleLimit = false;
	};

	FRangeBound& GetBound(const EAxisBound Bound) { return Bounds[static_cast<int32>(Bound)]; }
	const FRangeBound& GetBound(const EAxisBound Bound) const { return Bounds[static_cast<int32>(Bound)]; }
	static EAxisBound Other(const EAxisBound Bound) { return Bound == EAxisBound::Min ? EAxisBound::Max : EAxisBound::Min; }

	TOptional<float> GetRangeValue(const EAxisBound Bound) const;
	TOptional<float> GetStoredValue(const EAxisBound Bound) const;
	void OnRangeNumValueChanged(float FloatValue, const EAxisBound Bound);
	void OnRangeNumValueCommitted(float FloatValue, ETextCommit::Type CommitType, const EAxisBound Bound) const;
	void OnRangeSliderBegin(const EAxisBound Bound);
	void OnRangeSliderEnd(float FloatValue, const EAxisBound Bound);
	TOptional<float> GetStepLimit(const EAxisBound Bound) const;
	TOptional<float> GetSampleLimit(const EAxisBound Bound) const;
	TOptional<float> GetLowerLimit(const EAxisBound Bound) const;
	TOptional<float> GetUpperLimit(const EAxisBound Bound) const;
	void SetHeldAtSampleLimit(const EAxisBound Bound, const bool bHeld);
	float SnapToGridStep(float FloatValue, const EAxisBound Bound) const;
	float GetGridStep() const;
	bool IsSnapToGridEnabled() const;

private:
	FRangeBound Bounds[2];

	TSharedPtr<IPropertyHandle> GridNumProperty;
	TSharedPtr<IPropertyHandle> SnapToGridProperty;

	TWeakObjectPtr<const UBlendSpace> BlendSpace;
	int32 AxisIndex = INDEX_NONE;
};
