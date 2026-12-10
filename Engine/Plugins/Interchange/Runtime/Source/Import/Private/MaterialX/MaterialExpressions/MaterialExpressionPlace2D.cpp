// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialExpressionPlace2D.h"
#include "MaterialExpressionRotate2D.h"
#include "MaterialCompiler.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionRotator.h"
#include "Materials/MaterialExpressionsToMIRCommon.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionPlace2D)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXPlace2D"

UMaterialExpressionMaterialXPlace2D::UMaterialExpressionMaterialXPlace2D(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Structure to hold one-time initialization
	struct FConstructorStatics
	{
		FText NAME_MaterialX;
		FConstructorStatics()
			: NAME_MaterialX(LOCTEXT("MaterialX", "MaterialX"))
		{}
	};
	static FConstructorStatics ConstructorStatics;

#if WITH_EDITORONLY_DATA
	MenuCategories.Add(ConstructorStatics.NAME_MaterialX);
#endif
}

#if WITH_EDITOR
namespace
{
	template<typename ExpressionT>
	FExpressionInput NewExpression(const FExpressionInput& A, const FExpressionInput& B)
	{
		FExpressionInput ExpressionInput;

		ExpressionT* Expression = NewObject<ExpressionT>();
		Expression->A = A;
		Expression->B = B;

		ExpressionInput.Connect(0, Expression);

		return ExpressionInput;
	}
}

int32 UMaterialExpressionMaterialXPlace2D::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	auto Constant2Expression = [](FExpressionInput& Input, float X, float Y)
	{
		if(Input.GetTracedInput().Expression == nullptr)
		{
			UMaterialExpressionConstant2Vector* Expression = NewObject<UMaterialExpressionConstant2Vector>();
			Expression->R = X;
			Expression->G = Y;
			Input.Connect(0, Expression);
		}
	};

	auto InputMask = [](const FExpressionInput& Input, uint32 R, uint32 G, uint32 B, uint32 A)
	{
		UMaterialExpressionComponentMask* Mask = NewObject<UMaterialExpressionComponentMask>();
		Mask->R = R;
		Mask->G = G;
		Mask->B = B;
		Mask->A = A;
		Mask->Input = Input;

		FExpressionInput ExpressionInput;
		ExpressionInput.Connect(0, Mask);
		return ExpressionInput;
	};

	if(Coordinates.GetTracedInput().Expression == nullptr)
	{
		UMaterialExpressionTextureCoordinate* TextureCoordinate = NewObject<UMaterialExpressionTextureCoordinate>();
		TextureCoordinate->CoordinateIndex = ConstCoordinate;
		Coordinates.Connect(0, TextureCoordinate);
	}

	if(RotationAngle.GetTracedInput().Expression == nullptr)
	{
		UMaterialExpressionConstant* Expression = NewObject<UMaterialExpressionConstant>();
		Expression->R = ConstRotationAngle;
		RotationAngle.Connect(0, Expression);
	}

	Constant2Expression(Pivot, 0, 0);
	Constant2Expression(Scale, 1, 1);
	Constant2Expression(Offset, 0, 0);

	// We need to adjust the UVs to MaterialX UVs, Y is inverted
	FExpressionInput ScaleX = InputMask(Scale, 1, 0, 0, 0);
	FExpressionInput ScaleY = InputMask(Scale, 0, 1, 0, 0);
	FExpressionInput NegateScaleY;
	{
		UMaterialExpressionMultiply* NegateScaleYExp = NewObject<UMaterialExpressionMultiply>();
		NegateScaleYExp->ConstA = -1.f;
		NegateScaleYExp->B = ScaleY;
		NegateScaleY.Connect(0, NegateScaleYExp);
	}

	FExpressionInput AppendVectorScale = NewExpression<UMaterialExpressionAppendVector>(ScaleX, NegateScaleY);

	FExpressionInput SubPivot = NewExpression<UMaterialExpressionSubtract>(Coordinates, Pivot);
	FExpressionInput ApplyScale = NewExpression<UMaterialExpressionDivide>(SubPivot, AppendVectorScale);

	FExpressionInput ApplyRot;

	FExpressionInput Applyoffset = NewExpression<UMaterialExpressionSubtract>(ApplyRot, Offset);
	FExpressionInput AddPivot = NewExpression<UMaterialExpressionAdd>(Applyoffset, Pivot);

	// Readjust the UVs back
	FExpressionInput AddPivotX = InputMask(AddPivot, 1, 0, 0, 0);
	FExpressionInput AddPivotY = InputMask(AddPivot, 0, 1, 0, 0);
	FExpressionInput NegateAddPivotY;
	{
		UMaterialExpressionOneMinus* NegateAddPivotYExp = NewObject<UMaterialExpressionOneMinus>();
		NegateAddPivotYExp->Input = AddPivotY;
		NegateAddPivotY.Connect(0, NegateAddPivotYExp);
	}

	FExpressionInput AppendVectorAddPivot = NewExpression<UMaterialExpressionAppendVector>(AddPivotX, NegateAddPivotY);

	return AppendVectorAddPivot.Compile(Compiler);
}

void UMaterialExpressionMaterialXPlace2D::Build(MIR::FEmitter& Em)
{
	// Note: this Build does NOT match the legacy Compile, which has a latent bug:
	// FExpressionInput ApplyRot is declared but never wired up, so the legacy code drops the coordinates/scale/rotation
	// chain on the floor and returns roughly (Pivot - Offset) regardless of the input UVs.
	// UMaterialExpressionMaterialXPlace2D is deprecated and the importer now produces MX_Place2D material function calls instead.
	// This Build mirrors the MX_Place2D function: flip Y at entry to put the UV in MaterialX (Y-up) space,
	// run -pivot, /scale, rotate, -offset, +pivot all in that space, then flip Y back at exit.
	MIR::FValueRef UV = Coordinates.GetTracedInput().Expression
		? Em.Input(&Coordinates)
		: MaterialToMIR::EmitTexCoord(Em, ConstCoordinate);
	MIR::FValueRef PivotValue = Em.InputDefaultFloat2(&Pivot, { 0.0f, 0.0f });
	MIR::FValueRef ScaleValue = Em.InputDefaultFloat2(&Scale, { 1.0f, 1.0f });
	MIR::FValueRef OffsetValue = Em.InputDefaultFloat2(&Offset, { 0.0f, 0.0f });
	MIR::FValueRef AngleValue = Em.InputDefaultFloat(&RotationAngle, ConstRotationAngle);

	MIR::FValueRef One = Em.ConstantFloat(1.0f);

	// Flip Y at entry: UE (Y-down) UV → MaterialX (Y-up) UV.
	MIR::FValueRef UVX = Em.Swizzle(UV, MIR::FSwizzleMask(MIR::EVectorComponent::X));
	MIR::FValueRef UVY = Em.Swizzle(UV, MIR::FSwizzleMask(MIR::EVectorComponent::Y));
	MIR::FValueRef FlippedUV = Em.Vector(UVX, Em.Subtract(One, UVY));

	// -Pivot, /Scale (both in MaterialX UV space).
	MIR::FValueRef Translated = Em.Subtract(FlippedUV, PivotValue);
	MIR::FValueRef Scaled = Em.Divide(Translated, ScaleValue);

	// Rotate by the standard 2D math-CCW matrix. Because we're in Y-up space and re-flip at the end.
	// A positive value rotates UV coords counter-clockwise, and the image clockwise.
	MIR::FValueRef Radians = Em.Multiply(AngleValue, Em.ConstantFloat(float(UE_PI) / 180.0f));
	MIR::FValueRef SA = Em.Sin(Radians);
	MIR::FValueRef CA = Em.Cos(Radians);
	MIR::FValueRef ScaledX = Em.Swizzle(Scaled, MIR::FSwizzleMask(MIR::EVectorComponent::X));
	MIR::FValueRef ScaledY = Em.Swizzle(Scaled, MIR::FSwizzleMask(MIR::EVectorComponent::Y));
	MIR::FValueRef RotatedX = Em.Subtract(Em.Multiply(CA, ScaledX), Em.Multiply(SA, ScaledY));
	MIR::FValueRef RotatedY = Em.Add(Em.Multiply(SA, ScaledX), Em.Multiply(CA, ScaledY));
	MIR::FValueRef Rotated = Em.Vector(RotatedX, RotatedY);

	// -Offset, +Pivot (still in MaterialX UV space).
	MIR::FValueRef OffsetApplied = Em.Subtract(Rotated, OffsetValue);
	MIR::FValueRef FinalUV = Em.Add(OffsetApplied, PivotValue);

	// Flip Y back to UE UV space.
	MIR::FValueRef FinalX = Em.Swizzle(FinalUV, MIR::FSwizzleMask(MIR::EVectorComponent::X));
	MIR::FValueRef FinalY = Em.Swizzle(FinalUV, MIR::FSwizzleMask(MIR::EVectorComponent::Y));
	MIR::FValueRef FlippedY = Em.Subtract(One, FinalY);

	Em.Output(0, Em.Vector(FinalX, FlippedY));
}

void UMaterialExpressionMaterialXPlace2D::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX Place2D"));
}

void UMaterialExpressionMaterialXPlace2D::GetExpressionToolTip(TArray<FString>& OutToolTip)
{
	ConvertToMultilineToolTip(TEXT("Transform incoming UV texture coordinates from one 2D frame of reference to another."
								   "The order of operation is: -pivot, scale, rotate, translate, +pivot."),
							  75, OutToolTip);
}
#endif

#undef LOCTEXT_NAMESPACE 