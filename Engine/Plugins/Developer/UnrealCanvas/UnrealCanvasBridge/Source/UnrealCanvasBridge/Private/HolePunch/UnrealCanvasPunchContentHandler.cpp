// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchContentHandler.h"

TMap<FString, TArray<FUnrealCanvasPunchHandlerRegistry::FFactory>>& FUnrealCanvasPunchHandlerRegistry::Get()
{
	static TMap<FString, TArray<FFactory>> Registry;
	return Registry;
}

void FUnrealCanvasPunchHandlerRegistry::Register(const FString& ViewKind, FFactory Factory)
{
	Get().FindOrAdd(ViewKind).Add(MoveTemp(Factory));
}

const TArray<FUnrealCanvasPunchHandlerRegistry::FFactory>* FUnrealCanvasPunchHandlerRegistry::Find(const FString& ViewKind)
{
	return Get().Find(ViewKind);
}

TArray<FString> FUnrealCanvasPunchHandlerRegistry::GetViewKinds()
{
	TArray<FString> Kinds;
	Get().GetKeys(Kinds);
	return Kinds;
}
