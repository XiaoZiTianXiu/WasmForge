// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialExpressionRange.h"
#include "MaterialExpressionRemap.h"
#include "MaterialCompiler.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionIf.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionSign.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionRange)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXRange"

UMaterialExpressionMaterialXRange::UMaterialExpressionMaterialXRange(const FObjectInitializer& ObjectInitializer)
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

	ConstInputLow = 0.f;
	ConstInputHigh = 1.f;
	ConstTargetLow = 0.f;
	ConstTargetHigh = 1.f;
	ConstGamma = 1.f;
	bConstClamp = false;

#if WITH_EDITORONLY_DATA
	MenuCategories.Add(ConstructorStatics.NAME_MaterialX);
#endif
}

#if WITH_EDITOR
int32 UMaterialExpressionMaterialXRange::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	UMaterialExpressionMaterialXRemap* Remap1 = NewObject<UMaterialExpressionMaterialXRemap>();
	
	Remap1->Input = Input;
	Remap1->InputLow = InputLow;
	Remap1->InputHigh = InputHigh;
	Remap1->InputLowDefault = ConstInputLow;
	Remap1->InputHighDefault = ConstInputHigh;
	
	//First remap, we only take the inputs, the target is (0,1), constants will be applied when we compile
	Remap1->TargetLowDefault = 0.f;
	Remap1->TargetHighDefault = 1.f;

	//Inverse Gamma
	UMaterialExpressionDivide* InvGamma = NewObject<UMaterialExpressionDivide>();
	InvGamma->ConstA = 1.f;
	InvGamma->B = Gamma;
	InvGamma->ConstB = ConstGamma;

	//Abs Remap
	UMaterialExpressionAbs* AbsRemap1 = NewObject<UMaterialExpressionAbs>();
	AbsRemap1->Input.Connect(0, Remap1);

	//Gamma correct
	UMaterialExpressionPower* Power = NewObject<UMaterialExpressionPower>();
	Power->Base.Connect(0, AbsRemap1);
	Power->Exponent.Connect(0, InvGamma);

	// Sign of remap
	UMaterialExpressionSign* Sign = NewObject<UMaterialExpressionSign>();
	Sign->Input.Connect(0, Remap1);

	//Sign Gamma Correct
	UMaterialExpressionMultiply* GammaSign = NewObject<UMaterialExpressionMultiply>();
	GammaSign->A.Connect(0, Power);
	GammaSign->B.Connect(0, Sign);

	UMaterialExpressionMaterialXRemap* Remap2 = NewObject<UMaterialExpressionMaterialXRemap>();
	Remap2->Input.Connect(0, GammaSign);
	Remap2->InputLowDefault = 0.f;
	Remap2->InputHighDefault = 1.f;
	Remap2->TargetLow = TargetLow;
	Remap2->TargetHigh = TargetHigh;
	Remap2->TargetLowDefault = ConstTargetLow;
	Remap2->TargetHighDefault = ConstTargetHigh;

	// Only Create a Clamp expression if its an input
	if (Clamp.GetTracedInput().Expression)
	{
		UMaterialExpressionClamp* ExpressionClamp = NewObject<UMaterialExpressionClamp>();
		ExpressionClamp->Input.Connect(0, Remap2);
		ExpressionClamp->Min = TargetLow;
		ExpressionClamp->MinDefault = ConstTargetLow;
		ExpressionClamp->Max = TargetHigh;
		ExpressionClamp->MaxDefault = ConstTargetHigh;

		UMaterialExpressionIf * If = NewObject<UMaterialExpressionIf>();
		If->A = Clamp;
		If->ConstB = 1;

		If->AEqualsB.Connect(0, ExpressionClamp);
		If->AGreaterThanB.Connect(0, Remap2);
		If->ALessThanB.Connect(0, Remap2);

		return If->Compile(Compiler, OutputIndex);
	}
	else
	{
		if (bConstClamp)
		{
			UMaterialExpressionClamp* ExpressionClamp = NewObject<UMaterialExpressionClamp>();
			ExpressionClamp->Input.Connect(0, Remap2);
			ExpressionClamp->Min = TargetLow;
			ExpressionClamp->MinDefault = ConstTargetLow;
			ExpressionClamp->Max = TargetHigh;
			ExpressionClamp->MaxDefault = ConstTargetHigh;

			return ExpressionClamp->Compile(Compiler, OutputIndex);
		}
		else
		{
			return Remap2->Compile(Compiler, OutputIndex);
		}
	}
}

void UMaterialExpressionMaterialXRange::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef InputValue = Em.Input(&Input);
	MIR::FValueRef InputLowValue = Em.InputDefaultFloat(&InputLow, ConstInputLow);
	MIR::FValueRef InputHighValue = Em.InputDefaultFloat(&InputHigh, ConstInputHigh);
	MIR::FValueRef TargetLowValue = Em.InputDefaultFloat(&TargetLow, ConstTargetLow);
	MIR::FValueRef TargetHighValue = Em.InputDefaultFloat(&TargetHigh, ConstTargetHigh);
	MIR::FValueRef GammaValue = Em.InputDefaultFloat(&Gamma, ConstGamma);

	MIR::FValueRef One = Em.ConstantFloat(1.f);

	// Remap1: Input → [0, 1] using (Input - InputLow) / (InputHigh - InputLow)
	MIR::FValueRef Remap1 = Em.Divide(Em.Subtract(InputValue, InputLowValue), Em.Subtract(InputHighValue, InputLowValue));
	// Gamma correct with sign preservation: sign(Remap1) * pow(abs(Remap1), 1/Gamma)
	MIR::FValueRef InvGamma = Em.Divide(One, GammaValue);
	MIR::FValueRef AbsRemap1 = Em.Abs(Remap1);
	MIR::FValueRef PowValue = Em.Pow(AbsRemap1, InvGamma);
	MIR::FValueRef SignValue = Em.Sign(Remap1);
	MIR::FValueRef GammaSign = Em.Multiply(PowValue, SignValue);
	// Remap2: [0, 1] → [TargetLow, TargetHigh]
	MIR::FValueRef Remap2 = Em.Add(TargetLowValue, Em.Multiply(GammaSign, Em.Subtract(TargetHighValue, TargetLowValue)));

	MIR::FValueRef ClampedValue = Em.Clamp(Remap2, TargetLowValue, TargetHighValue);

	MIR::FValueRef OutputValue;
	if (Clamp.GetTracedInput().Expression)
	{
		// Legacy: If(Clamp, 1, Remap2, Clamped, Remap2, default-threshold) → equals branch yields Clamped, else Remap2.
		MIR::FValueRef ClampInputValue = Em.Input(&Clamp);
		MIR::FValueRef Threshold = Em.ConstantFloat(0.00001f);
		MIR::FValueRef EqualsCond = Em.LessThanOrEquals(Em.Abs(Em.Subtract(ClampInputValue, One)), Threshold);
		OutputValue = Em.Branch(EqualsCond, ClampedValue, Remap2);
	}
	else if (bConstClamp)
	{
		OutputValue = ClampedValue;
	}
	else
	{
		OutputValue = Remap2;
	}

	Em.Output(0, OutputValue);
}

void UMaterialExpressionMaterialXRange::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX Range"));
}
#endif

#undef LOCTEXT_NAMESPACE 