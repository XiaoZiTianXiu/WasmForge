// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/PCGEditPoints.h"

#include "PCGContext.h"
#include "PCGPin.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGEditPoints)

FPCGElementPtr UPCGEditPointsSettings::CreateElement() const
{
	return MakeShared<FPCGEditPointsElement>();
}

bool FPCGEditPointsElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);

	TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel);
	Context->OutputData.TaggedData.Append(Inputs);

	return true;
}
