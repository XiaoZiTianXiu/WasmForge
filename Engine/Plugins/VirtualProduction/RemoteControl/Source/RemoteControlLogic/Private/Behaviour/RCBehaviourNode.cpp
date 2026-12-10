// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Behaviour/RCBehaviourNode.h"
#include "RCVirtualProperty.h"
#include "Behaviour/RCBehaviour.h"
#include "Controller/RCController.h"

void URCBehaviourNode::PreExecute(URCBehaviour* InBehaviour) const
{
}

bool URCBehaviourNode::Execute(URCBehaviour* InBehaviour) const
{
	return false;
}

bool URCBehaviourNode::IsSupported(URCBehaviour* InBehaviour) const
{
	return false;
}

void URCBehaviourNode::OnPassed(URCBehaviour* InBehaviour) const
{
}

UClass* URCBehaviourNode::GetBehaviourClass() const
{
	return URCBehaviour::StaticClass();
}

TFunction<bool(const TPair<EPropertyBagPropertyType, UObject*>)> URCBehaviourNode::GetIsSupportedCallback(URCBehaviour* InBehaviour)
{
	return[InBehaviour](const TPair<EPropertyBagPropertyType, UObject*> InPair)
	{
		if (const URCController* RCController = InBehaviour->ControllerWeakPtr.Get())
		{
			EPropertyBagPropertyType ValueType = RCController->GetValueType();

			if (ValueType == EPropertyBagPropertyType::Enum && InPair.Key == EPropertyBagPropertyType::Enum)
			{
				return true;
			}

			return ValueType == InPair.Key && RCController->GetValueTypeObjectWeakPtr() == InPair.Value;
		}
		
		return false;
	};
}
