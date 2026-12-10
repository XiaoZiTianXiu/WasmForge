// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Injection/K2Node_AnimNextInjection.h"
#include "Injection/InjectionCallbackProxy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(K2Node_AnimNextInjection)

#define LOCTEXT_NAMESPACE "K2Node_AnimNextInjection"

UK2Node_AnimNextInjection::UK2Node_AnimNextInjection()
{
	ProxyFactoryFunctionName = GET_FUNCTION_NAME_CHECKED(UInjectionCallbackProxy, CreateProxyObjectForInjection);
	ProxyFactoryClass = UInjectionCallbackProxy::StaticClass();
	ProxyClass = UInjectionCallbackProxy::StaticClass();
}

FText UK2Node_AnimNextInjection::GetTooltipText() const
{
	return LOCTEXT("K2Node_Injection_Tooltip", "Injects animation into an AnimNext component");
}

FText UK2Node_AnimNextInjection::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("Inject", "Inject");
}

FText UK2Node_AnimNextInjection::GetMenuCategory() const
{
	return LOCTEXT("InjectCategory", "Animation|AnimNext");
}

#undef LOCTEXT_NAMESPACE
