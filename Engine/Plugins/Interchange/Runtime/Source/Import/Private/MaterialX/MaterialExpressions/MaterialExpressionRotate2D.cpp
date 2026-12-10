// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialExpressionRotate2D.h"
#include "MaterialCompiler.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionRotate2D)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXRotate2D"

UMaterialExpressionMaterialXRotate2D::UMaterialExpressionMaterialXRotate2D(const FObjectInitializer& ObjectInitializer)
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
int32 UMaterialExpressionMaterialXRotate2D::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	if(!Input.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing Rotate2D input"));
	}

	int32 IndexInput = Input.Compile(Compiler);
	int32 IndexAngle = RotationAngle.GetTracedInput().Expression ? RotationAngle.Compile(Compiler) : Compiler->Constant(ConstRotationAngle);

	int32 RotationRadians = Compiler->Mul(IndexAngle, Compiler->Constant(float(UE_PI) / 180.f));
	int32 SA = Compiler->Sine(RotationRadians);
	int32 CA = Compiler->Cosine(RotationRadians);

	int32 InputX = Compiler->ComponentMask(IndexInput, true, false, false, false);
	int32 InputY = Compiler->ComponentMask(IndexInput, false, true, false, false);
	
	return Compiler->AppendVector(
		Compiler->Add(Compiler->Mul(CA, InputX),
					  Compiler->Mul(SA, InputY)),

		Compiler->Sub(Compiler->Mul(CA, InputY),
					  Compiler->Mul(SA, InputX))
	);
}

void UMaterialExpressionMaterialXRotate2D::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef InputValue = Em.Input(&Input);
	MIR::FValueRef AngleValue = Em.InputDefaultFloat(&RotationAngle, ConstRotationAngle);

	MIR::FValueRef Radians = Em.Multiply(AngleValue, Em.ConstantFloat(float(UE_PI) / 180.f));
	MIR::FValueRef SA = Em.Sin(Radians);
	MIR::FValueRef CA = Em.Cos(Radians);

	MIR::FValueRef InputX = Em.Swizzle(InputValue, MIR::FSwizzleMask(true, false, false, false));
	MIR::FValueRef InputY = Em.Swizzle(InputValue, MIR::FSwizzleMask(false, true, false, false));

	MIR::FValueRef X = Em.Add(Em.Multiply(CA, InputX), Em.Multiply(SA, InputY));
	MIR::FValueRef Y = Em.Subtract(Em.Multiply(CA, InputY), Em.Multiply(SA, InputX));

	Em.Output(0, Em.Vector(X, Y));
}

void UMaterialExpressionMaterialXRotate2D::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX Rotate2D"));
}

void UMaterialExpressionMaterialXRotate2D::GetExpressionToolTip(TArray<FString>& OutToolTip)
{
	OutToolTip.Add(TEXT("rotates a vector2 value about the origin in 2D."));
}
#endif

#undef LOCTEXT_NAMESPACE 