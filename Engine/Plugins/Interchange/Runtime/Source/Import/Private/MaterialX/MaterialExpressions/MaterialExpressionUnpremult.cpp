// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialExpressionUnpremult.h"
#include "MaterialCompiler.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionUnpremult)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXUnpremult"

UMaterialExpressionMaterialXUnpremult::UMaterialExpressionMaterialXUnpremult(const FObjectInitializer& ObjectInitializer)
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
int32 UMaterialExpressionMaterialXUnpremult::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	if(!Input.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing Unpremult input"));
	}

	int32 IndexInput = Input.Compile(Compiler);
	int32 RGB = Compiler->ComponentMask(IndexInput, true, true, true, false);
	int32 Alpha = Compiler->ComponentMask(IndexInput, false, false, false, true);

	int32 Unpremult = Compiler->AppendVector(Compiler->Div(RGB, Alpha), Alpha);
	return Compiler->If(Alpha, Compiler->Constant(0.f), Unpremult, IndexInput, Unpremult, Compiler->Constant(0.00001f));
}

void UMaterialExpressionMaterialXUnpremult::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef InputValue = Em.Input(&Input);

	MIR::FValueRef RgbValue = Em.Swizzle(InputValue, MIR::FSwizzleMask(true, true, true, false));
	MIR::FValueRef AlphaChannel = Em.Swizzle(InputValue, MIR::FSwizzleMask(false, false, false, true));

	MIR::FValueRef Unpremult = Em.Vector(Em.Divide(RgbValue, AlphaChannel), AlphaChannel);
	// Legacy If(Alpha, 0, Unpremult, Input, Unpremult, threshold): |Alpha| <= threshold -> Input (passthrough), else Unpremult.
	MIR::FValueRef Threshold = Em.ConstantFloat(0.00001f);
	MIR::FValueRef EqualsCond = Em.LessThanOrEquals(Em.Abs(AlphaChannel), Threshold);
	Em.Output(0, Em.Branch(EqualsCond, InputValue, Unpremult));
}

void UMaterialExpressionMaterialXUnpremult::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX Unpremult"));
}

#endif

#undef LOCTEXT_NAMESPACE 