// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Expressions/Input/TG_Expression_Color.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_Expression_Color)

void UTG_Expression_Color::Evaluate(FTG_EvaluationContext* InContext)
{
	Super::Evaluate(InContext);
	
	ValueOut = Color;
}

void UTG_Expression_Color::SetTitleName(FName NewName)
{
	GetParentNode()->GetInputPin("Color")->SetAliasName(NewName);
}

FName UTG_Expression_Color::GetTitleName() const
{
	return GetParentNode()->GetInputPin("Color")->GetAliasName();
}
