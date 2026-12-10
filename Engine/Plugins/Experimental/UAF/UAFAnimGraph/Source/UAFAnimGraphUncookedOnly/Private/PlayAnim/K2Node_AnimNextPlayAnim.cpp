// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlayAnim/K2Node_AnimNextPlayAnim.h"

#include "PlayAnim/PlayAnimCallbackProxy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(K2Node_AnimNextPlayAnim)

#define LOCTEXT_NAMESPACE "K2Node_AnimNextPlayAnim"

UK2Node_AnimNextPlayAnim::UK2Node_AnimNextPlayAnim()
{
	ProxyFactoryFunctionName = GET_FUNCTION_NAME_CHECKED(UPlayAnimCallbackProxy, CreateProxyObjectForPlayAnim);
	ProxyFactoryClass = UPlayAnimCallbackProxy::StaticClass();
	ProxyClass = UPlayAnimCallbackProxy::StaticClass();
}

FText UK2Node_AnimNextPlayAnim::GetTooltipText() const
{
	return LOCTEXT("K2Node_PlayAnim_Tooltip", "Plays an Animation Sequence on an AnimNextComponent");
}

FText UK2Node_AnimNextPlayAnim::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("PlayAnim", "Play Animation");
}

FText UK2Node_AnimNextPlayAnim::GetMenuCategory() const
{
	return LOCTEXT("PlayAnimCategory", "Animation|AnimNext");
}

#undef LOCTEXT_NAMESPACE
