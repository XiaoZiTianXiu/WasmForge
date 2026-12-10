// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreePropertyFunctionBase.h"
#include "StateTreePropertyBindings.h"

#if WITH_EDITOR
#include "EdGraphSchema_K2.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreePropertyFunctionBase)

#if WITH_EDITOR
FColor FStateTreePropertyFunctionBase::GetIconColor() const
{
	if (const FProperty* OutputProperty = UE::StateTree::GetStructSingleOutputProperty(*GetInstanceDataType()))
	{
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		check(Schema);

		FEdGraphPinType PinType;
		if (Schema->ConvertPropertyToPinType(OutputProperty, PinType))
		{
			return Schema->GetPinTypeColor(PinType).ToFColor(true);
		}
	}

	return Super::GetIconColor();
}
#endif