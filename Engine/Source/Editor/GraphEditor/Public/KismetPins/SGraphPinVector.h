// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "SGraphPin.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SWidget.h"
#include "SVectorTextBox.h"
#include "ScopedTransaction.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AxisDisplayInfo.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"

class SWidget;
class UEdGraphPin;

extern GRAPHEDITOR_API TAutoConsoleVariable<bool> CVarGraphEditorLUFViewVector;
extern GRAPHEDITOR_API TAutoConsoleVariable<bool> CVarGraphEditorLUFViewRotator;

template <typename NumericType>
class SGraphPinVector;

template <typename NumericType>
struct TWidgetTypeTraits<SGraphPinVector<NumericType>>
{
	static constexpr bool SupportsInvalidation() { return true; }
};

template <typename NumericType>
class SGraphPinVector : public SGraphPin
{
	using FVectorType = UE::Math::TVector<NumericType>;

public:
	SLATE_BEGIN_ARGS(SGraphPinVector) {}
		SLATE_ARGUMENT(bool, bIsSpatial)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj)
	{
		bIsSpatial = InArgs._bIsSpatial;
		SGraphPin::Construct(SGraphPin::FArguments(), InGraphPinObj);
	}

protected:

	virtual TSharedRef<SWidget> GetDefaultValueWidget() override
	{
		if (IsRotator())
		{
			return IsLUFViewMode() ? BuildLUFRotatorWidget() : BuildRotatorWidget();
		}
		return IsLUFViewMode() ? BuildLUFVectorWidget() : BuildVectorWidget();
	}

private:

	TSharedRef<SWidget> BuildVectorWidget()
	{
		return SNew(SVectorTextBox<NumericType>)
			.VisibleText_0(this, &SGraphPinVector::GetVector_X)
			.VisibleText_1(this, &SGraphPinVector::GetVector_Y)
			.VisibleText_2(this, &SGraphPinVector::GetVector_Z)
			.Label_0(MakeAxisLabel(EAxisList::X))
			.Label_1(MakeAxisLabel(EAxisList::Y))
			.Label_2(MakeAxisLabel(EAxisList::Z))
			.ToolTip_0(MakeVectorTooltip(EAxisList::X))
			.ToolTip_1(MakeVectorTooltip(EAxisList::Y))
			.ToolTip_2(MakeVectorTooltip(EAxisList::Z))
			.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
			.IsEnabled(this, &SGraphPin::GetDefaultValueIsEditable)
			.OnNumericCommitted_Box_0(this, &SGraphPinVector::SetVector_X)
			.OnNumericCommitted_Box_1(this, &SGraphPinVector::SetVector_Y)
			.OnNumericCommitted_Box_2(this, &SGraphPinVector::SetVector_Z);
	}

	TSharedRef<SWidget> BuildLUFVectorWidget()
	{
		return SNew(SVectorTextBox<NumericType>)
			.VisibleText_0(this, &SGraphPinVector::GetLUFVector_Left)
			.VisibleText_1(this, &SGraphPinVector::GetLUFVector_Up)
			.VisibleText_2(this, &SGraphPinVector::GetLUFVector_Forward)
			.Label_0(MakeAxisLabel(EAxisList::Left))
			.Label_1(MakeAxisLabel(EAxisList::Up))
			.Label_2(MakeAxisLabel(EAxisList::Forward))
			.ToolTip_0(MakeVectorTooltip(EAxisList::Left))
			.ToolTip_1(MakeVectorTooltip(EAxisList::Up))
			.ToolTip_2(MakeVectorTooltip(EAxisList::Forward))
			.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
			.IsEnabled(this, &SGraphPin::GetDefaultValueIsEditable)
			.OnNumericCommitted_Box_0(this, &SGraphPinVector::SetLUFVector_Left)
			.OnNumericCommitted_Box_1(this, &SGraphPinVector::SetLUFVector_Up)
			.OnNumericCommitted_Box_2(this, &SGraphPinVector::SetLUFVector_Forward);
	}

	TSharedRef<SWidget> BuildRotatorWidget()
	{
		return SNew(SVectorTextBox<NumericType>)
			.VisibleText_0(this, &SGraphPinVector::GetRotator_Roll)
			.VisibleText_1(this, &SGraphPinVector::GetRotator_Pitch)
			.VisibleText_2(this, &SGraphPinVector::GetRotator_Yaw)
			.Label_0(MakeAxisLabel(EAxisList::X))
			.Label_1(MakeAxisLabel(EAxisList::Y))
			.Label_2(MakeAxisLabel(EAxisList::Z))
			.ToolTip_0(MakeRotatorTooltip(EAxisList::X))
			.ToolTip_1(MakeRotatorTooltip(EAxisList::Y))
			.ToolTip_2(MakeRotatorTooltip(EAxisList::Z))
			.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
			.IsEnabled(this, &SGraphPin::GetDefaultValueIsEditable)
			.OnNumericCommitted_Box_0(this, &SGraphPinVector::SetRotator_Roll)
			.OnNumericCommitted_Box_1(this, &SGraphPinVector::SetRotator_Pitch)
			.OnNumericCommitted_Box_2(this, &SGraphPinVector::SetRotator_Yaw);
	}

	TSharedRef<SWidget> BuildLUFRotatorWidget()
	{
		return SNew(SVectorTextBox<NumericType>)
			.VisibleText_0(this, &SGraphPinVector::GetLUFRotator_Left)
			.VisibleText_1(this, &SGraphPinVector::GetLUFRotator_Up)
			.VisibleText_2(this, &SGraphPinVector::GetLUFRotator_Forward)
			.Label_0(MakeAxisLabel(EAxisList::Left))
			.Label_1(MakeAxisLabel(EAxisList::Up))
			.Label_2(MakeAxisLabel(EAxisList::Forward))
			.ToolTip_0(MakeLUFRotationTooltip(EAxisList::Left))
			.ToolTip_1(MakeLUFRotationTooltip(EAxisList::Up))
			.ToolTip_2(MakeLUFRotationTooltip(EAxisList::Forward))
			.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
			.IsEnabled(this, &SGraphPin::GetDefaultValueIsEditable)
			.OnNumericCommitted_Box_0(this, &SGraphPinVector::SetLUFRotator_Left)
			.OnNumericCommitted_Box_1(this, &SGraphPinVector::SetLUFRotator_Up)
			.OnNumericCommitted_Box_2(this, &SGraphPinVector::SetLUFRotator_Forward);
	}

	bool IsRotator() const
	{
		return GraphPinObj->PinType.PinSubCategoryObject == TBaseStructure<FRotator>::Get();
	}

	bool IsLUFViewMode() const
	{
		if(AxisDisplayInfo::GetAxisDisplayCoordinateSystem() == EAxisList::LeftUpForward)
		{
			if(IsRotator())
			{
				return CVarGraphEditorLUFViewRotator.GetValueOnGameThread();
			}

			if(bIsSpatial)
			{
				return CVarGraphEditorLUFViewVector.GetValueOnGameThread();
			}
		}

		return false;
	}

	TArray<FString> GetComponentArray() const
	{
		TArray<FString> Components;
		FString DefaultString = GraphPinObj->GetDefaultAsString();
		DefaultString.TrimStartInline();
		DefaultString.TrimEndInline();
		DefaultString.ParseIntoArray(Components, TEXT(","), true);
		return Components;
	}

	FVectorType ConvertDefaultValueStringToVector() const
	{
		const TArray<FString> Components = GetComponentArray();
		FVectorType Vec = FVectorType::ZeroVector;
		TDefaultNumericTypeInterface<NumericType> NumericTypeInterface{};
		if (Components.Num() == 3)
		{
			Vec.X = NumericTypeInterface.FromString(Components[0], 0).Get(0);
			Vec.Y = NumericTypeInterface.FromString(Components[1], 0).Get(0);
			Vec.Z = NumericTypeInterface.FromString(Components[2], 0).Get(0);
		}
		return Vec;
	}

	FRotator ParseStoredRotator() const
	{
		const FVectorType V = ConvertDefaultValueStringToVector();
		return FRotator(V.X, V.Y, V.Z);
	}

	FString ReadStoredComponent(int32 StoredIdx) const
	{
		const TArray<FString> Components = GetComponentArray();
		if (StoredIdx >= 0 && StoredIdx < Components.Num())
		{
			return Components[StoredIdx];
		}
		return FString(TEXT("0"));
	}

	FString ReadStoredComponentNegated(int32 StoredIdx) const
	{
		TDefaultNumericTypeInterface<NumericType> NumericTypeInterface{};
		const NumericType Stored = NumericTypeInterface.FromString(ReadStoredComponent(StoredIdx), 0).Get(0);
		const NumericType Flipped = FMath::IsNearlyZero(Stored) ? static_cast<NumericType>(0) : -Stored;
		return LexToString(Flipped);
	}

	void WriteStoredComponent(int32 StoredIdx, NumericType NewValue)
	{
		if (GraphPinObj->IsPendingKill())
		{
			return;
		}

		FVectorType NewVector = ConvertDefaultValueStringToVector();
		NumericType OldValue = NewVector[StoredIdx];
		if (FMath::IsNearlyEqual(OldValue, NewValue))
		{
			return;
		}

		NewVector[StoredIdx] = NewValue;

		const FScopedTransaction Transaction(NSLOCTEXT("GraphEditor", "ChangeVectorPinValue", "Change Vector Pin Value"));
		GraphPinObj->Modify();

		const FString DefaultValue = FString::Format(TEXT("{0},{1},{2}"), { NewVector.X, NewVector.Y, NewVector.Z });
		GraphPinObj->GetSchema()->TrySetDefaultValue(*GraphPinObj, DefaultValue);
	}

	FString GetVector_X() const 
	{ 
		return ReadStoredComponent(0); 
	}

	FString GetVector_Y() const 
	{ 
		return ReadStoredComponent(1); 
	}

	FString GetVector_Z() const 
	{ 
		return ReadStoredComponent(2); 
	}

	void SetVector_X(NumericType V, ETextCommit::Type) 
	{ 
		WriteStoredComponent(0, V); 
	}

	void SetVector_Y(NumericType V, ETextCommit::Type) 
	{ 
		WriteStoredComponent(1, V); 
	}

	void SetVector_Z(NumericType V, ETextCommit::Type) 
	{ 
		WriteStoredComponent(2, V); 
	}

	FString GetLUFVector_Left() const    
	{ 
		return ReadStoredComponentNegated(1); 
	}

	FString GetLUFVector_Up() const      
	{ 
		return ReadStoredComponent(2); 
	}

	FString GetLUFVector_Forward() const 
	{ 
		return ReadStoredComponent(0); 
	}

	void SetLUFVector_Left(NumericType V, ETextCommit::Type)
	{
		const NumericType Stored = FMath::IsNearlyZero(V) ? static_cast<NumericType>(0) : -V;
		WriteStoredComponent(1, Stored);
	}

	void SetLUFVector_Up(NumericType V, ETextCommit::Type)      
	{ 
		WriteStoredComponent(2, V); 
	}

	void SetLUFVector_Forward(NumericType V, ETextCommit::Type) 
	{ 
		WriteStoredComponent(0, V); 
	}

	FString GetRotator_Roll() const  
	{ 
		return ReadStoredComponent(2); 
	}

	FString GetRotator_Pitch() const 
	{ 
		return ReadStoredComponent(0); 
	}

	FString GetRotator_Yaw() const   
	{ 
		return ReadStoredComponent(1); 
	}

	void SetRotator_Roll(NumericType V, ETextCommit::Type)  
	{ 
		WriteStoredComponent(2, V); 
	}

	void SetRotator_Pitch(NumericType V, ETextCommit::Type) 
	{ 
		WriteStoredComponent(0, V); 
	}

	void SetRotator_Yaw(NumericType V, ETextCommit::Type)   
	{ 
		WriteStoredComponent(1, V); 
	}

	FString GetLUFEulerComponent(int32 EulerIndex) const
	{
		RefreshLUFCacheIfStale();
		return LexToString(static_cast<NumericType>((*CachedLUFEuler)[EulerIndex]));
	}

	FString GetLUFRotator_Left() const    
	{ 
		return GetLUFEulerComponent(0); 
	}

	FString GetLUFRotator_Up() const      
	{ 
		return GetLUFEulerComponent(1); 
	}

	FString GetLUFRotator_Forward() const 
	{ 
		return GetLUFEulerComponent(2); 
	}

	void SetLUFEulerComponent(int32 EulerIndex, NumericType NewValue)
	{
		if (GraphPinObj->IsPendingKill())
		{
			return;
		}

		RefreshLUFCacheIfStale();
		FVector NewEuler = *CachedLUFEuler;
		if (FMath::IsNearlyEqual(NewEuler[EulerIndex], NewValue))
		{
			return;
		}
		NewEuler[EulerIndex] = NewValue;

		const FQuat NewQuat = ConvertFromLUFEulerDeg(NewEuler);
		const FRotator NewRot(NewQuat);

		const FScopedTransaction Transaction(NSLOCTEXT("GraphEditor", "ChangeVectorPinValue", "Change Vector Pin Value"));
		GraphPinObj->Modify();

		const FString DefaultValue = FString::Format(TEXT("{0},{1},{2}"), { NewRot.Pitch, NewRot.Yaw, NewRot.Roll });
		GraphPinObj->GetSchema()->TrySetDefaultValue(*GraphPinObj, DefaultValue);

		// Pin cache to the displayed euler (not the round-tripped one) to prevent drift at the singularity.
		CachedLUFEuler = NewEuler;
		CachedLUFQuat = NewQuat;
	}

	void SetLUFRotator_Left(NumericType V, ETextCommit::Type)    
	{ 
		SetLUFEulerComponent(0, V); 
	}

	void SetLUFRotator_Up(NumericType V, ETextCommit::Type)      
	{ 
		SetLUFEulerComponent(1, V); 
	}

	void SetLUFRotator_Forward(NumericType V, ETextCommit::Type) 
	{ 
		SetLUFEulerComponent(2, V); 
	}

	static TAttribute<FText> MakeAxisLabel(EAxisList::Type Axis)
	{
		return TAttribute<FText>::CreateLambda([Axis]{ return AxisDisplayInfo::GetAxisDisplayNameShort(Axis); });
	}

	static TAttribute<FText> MakeVectorTooltip(EAxisList::Type Axis)
	{
		return TAttribute<FText>::CreateLambda([Axis]() -> FText
		{
			switch (Axis)
			{
			case EAxisList::X:       
				return NSLOCTEXT("VectorTextBox", "VectorNodeXAxisValueLabel_ToolTip", "X value");
			case EAxisList::Y:       
				return NSLOCTEXT("VectorTextBox", "VectorNodeYAxisValueLabel_ToolTip", "Y value");
			case EAxisList::Z:       
				return NSLOCTEXT("VectorTextBox", "VectorNodeZAxisValueLabel_ToolTip", "Z value");
			case EAxisList::Left:    
				return NSLOCTEXT("VectorTextBox", "VectorNodeLeftAxisValueLabel_ToolTip", "Left value");
			case EAxisList::Up:      
				return NSLOCTEXT("VectorTextBox", "VectorNodeUpAxisValueLabel_ToolTip", "Up value");
			case EAxisList::Forward: 
				return NSLOCTEXT("VectorTextBox", "VectorNodeForwardAxisValueLabel_ToolTip", "Forward value");
			default: 
				return FText::GetEmpty();
			}
		});
	}

	static TAttribute<FText> MakeRotatorTooltip(EAxisList::Type Axis)
	{
		return TAttribute<FText>::CreateLambda([Axis]() -> FText
		{
			switch (Axis)
			{
			case EAxisList::X: 
				return NSLOCTEXT("VectorTextBox", "VectorNodeRollValueLabel_ToolTip", "Roll value (around X)");
			case EAxisList::Y: 
				return NSLOCTEXT("VectorTextBox", "VectorNodePitchValueLabel_ToolTip", "Pitch value (around Y)");
			case EAxisList::Z: 
				return NSLOCTEXT("VectorTextBox", "VectorNodeYawValueLabel_Tooltip", "Yaw value (around Z)");
			default: 
				return FText::GetEmpty();
			}
		});
	}

	static TAttribute<FText> MakeLUFRotationTooltip(EAxisList::Type Axis)
	{
		return TAttribute<FText>::CreateLambda([Axis]() -> FText
		{
			switch (Axis)
			{
			case EAxisList::Left:    
				return NSLOCTEXT("VectorTextBox", "VectorNodeLeftRotationValueLabel_ToolTip", "Left rotation value");
			case EAxisList::Up:      
				return NSLOCTEXT("VectorTextBox", "VectorNodeUpRotationValueLabel_ToolTip", "Up rotation value");
			case EAxisList::Forward: 
				return NSLOCTEXT("VectorTextBox", "VectorNodeForwardRotationValueLabel_ToolTip", "Forward rotation value");
			default: 
				return FText::GetEmpty();
			}
		});
	}

	static FVector ConvertToLUFEulerDeg(const FQuat& Q)
	{
		const TTuple<FQuat::FReal, FQuat::FReal, FQuat::FReal> Rads = Q.GetNormalized().ToLUFEuler();
		auto Sanitize = [](FQuat::FReal V) -> FQuat::FReal
		{
			return FMath::IsNearlyZero(V) ? FQuat::FReal(0) : V;
		};
		const FVector RadsV(Sanitize(Rads.Get<0>()), Sanitize(Rads.Get<1>()), Sanitize(Rads.Get<2>()));
		return FMath::RadiansToDegrees(RadsV);
	}

	static FQuat ConvertFromLUFEulerDeg(const FVector& EulerDeg)
	{
		const FVector Rads = FMath::DegreesToRadians(EulerDeg);
		FQuat Q = FQuat::MakeFromLUFEuler(TTuple<FQuat::FReal, FQuat::FReal, FQuat::FReal>(Rads.X, Rads.Y, Rads.Z));
		Q.Normalize();
		return Q;
	}

	void RefreshLUFCacheIfStale() const
	{
		const FQuat Q = ParseStoredRotator().Quaternion().GetNormalized();
		if (!CachedLUFEuler.IsSet() || !CachedLUFQuat.Equals(Q, UE_THRESH_QUAT_NORMALIZED))
		{
			CachedLUFEuler = ConvertToLUFEulerDeg(Q);
			CachedLUFQuat = Q;
		}
	}

	bool bIsSpatial = false;
	mutable TOptional<FVector> CachedLUFEuler;
	mutable FQuat CachedLUFQuat = FQuat::Identity;
};
