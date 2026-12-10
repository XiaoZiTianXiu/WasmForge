// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Expressions/Input/TG_Expression_Vector.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_Expression_Vector)

void UTG_Expression_Vector::Evaluate(FTG_EvaluationContext* InContext)
{
	Super::Evaluate(InContext);

	// The Value is updated either as an input or as a setting and then becomes the output for this expression
	// The pin out is named "ValueOut"
	ValueOut = Vector;
}

void UTG_Expression_Vector::SetTitleName(FName NewName)
{
	GetParentNode()->GetInputPin(GET_MEMBER_NAME_CHECKED(UTG_Expression_Vector, Vector))->SetAliasName(NewName);
}

FName UTG_Expression_Vector::GetTitleName() const
{
	return GetParentNode()->GetInputPin(GET_MEMBER_NAME_CHECKED(UTG_Expression_Vector, Vector))->GetAliasName();
}
