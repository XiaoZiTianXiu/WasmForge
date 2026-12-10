// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprint/WidgetChild.h"

#include "CoreMinimal.h"
#include "Blueprint/WidgetTree.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WidgetChild)


FWidgetChild::FWidgetChild()
{}

FWidgetChild::FWidgetChild(const class UUserWidget* Outer, FName InWidgetName)
	:WidgetName(InWidgetName)
{
	if (!WidgetName.IsNone() && Outer && Outer->WidgetTree)
	{
		WidgetPtr = Outer->WidgetTree->FindWidget(WidgetName);
	}
}

UWidget* FWidgetChild::Resolve(const UWidgetTree* WidgetTree)
{
	if (!WidgetName.IsNone() && WidgetTree)
	{
		WidgetPtr = WidgetTree->FindWidget(WidgetName);		
	}
	else
	{
		WidgetPtr = nullptr;
	}
	
	return WidgetPtr.Get();
}
