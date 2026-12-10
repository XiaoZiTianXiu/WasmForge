// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Expressions/Filter/TG_Expression_EdgeDetect.h"
#include "Transform/Expressions/T_Filter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_Expression_EdgeDetect)

void UTG_Expression_EdgeDetect::Evaluate(FTG_EvaluationContext* InContext)
{
	Super::Evaluate(InContext);

	if (!Input)
	{
		Output = FTG_Texture::GetBlack();
		return;
	}

	Output = T_Filter::CreateEdgeDetect(InContext->Cycle, Output.GetBufferDescriptor(), Input, Thickness, InContext->TargetId);
}
