// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debug/GameplayDebuggerCategory_HTN.h"

#if WITH_GAMEPLAY_DEBUGGER_MENU

FGameplayDebuggerCategory_HTN::FGameplayDebuggerCategory_HTN()
{
}

TSharedRef<FGameplayDebuggerCategory> FGameplayDebuggerCategory_HTN::MakeInstance()
{
	return MakeShareable(new FGameplayDebuggerCategory_HTN());
}

void FGameplayDebuggerCategory_HTN::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
}

void FGameplayDebuggerCategory_HTN::DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext)
{

}

#endif // WITH_GAMEPLAY_DEBUGGER_MENU
