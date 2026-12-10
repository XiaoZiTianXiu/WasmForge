// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Variables/K2Node_AnimNextComponentSetVariable.h"
#include "Injection/InjectionCallbackProxy.h"
#include "K2Node_InjectionCallbackProxySetVariable.generated.h"

/** A custom node that supports SetVariable functionality */
UCLASS()
class UK2Node_InjectionCallbackProxySetVariable : public UK2Node_AnimNextComponentSetVariable
{
	GENERATED_BODY()

public:
	UK2Node_InjectionCallbackProxySetVariable()
	{
		FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UInjectionCallbackProxy, SetVariable), UInjectionCallbackProxy::StaticClass());
	}
};
