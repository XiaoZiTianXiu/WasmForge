// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantWebJavaScriptDelegateBinder.h"

#include "Containers/UnrealString.h"
#include "UObject/Object.h"

namespace UE::AIAssistant
{
	FScopedWebJavaScriptDelegateBinder::FScopedWebJavaScriptDelegateBinder(
		IWebJavaScriptDelegateBinder& Binder, const FString& Name, UObject* Object,
		bool bIsPermanent) :
		WebJavaScriptDelegateBinder(Binder),
		BoundObjectName(Name),
		BoundObject(Object),
		bIsPermanentBinding(bIsPermanent)
	{
		WebJavaScriptDelegateBinder.BindUObject(
			BoundObjectName, BoundObject, bIsPermanentBinding);
	}

	FScopedWebJavaScriptDelegateBinder::~FScopedWebJavaScriptDelegateBinder()
	{
		WebJavaScriptDelegateBinder.UnbindUObject(
			BoundObjectName, BoundObject, bIsPermanentBinding);
	}
}