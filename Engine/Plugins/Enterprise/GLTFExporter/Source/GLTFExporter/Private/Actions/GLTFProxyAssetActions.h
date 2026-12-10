// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

struct FToolMenuSection;
struct FToolMenuContext;

class FGLTFProxyAssetActions
{
public:

	static FName MenuName;
	static FName SectionName;
	static FName EntryName;

	static void AddMenuEntry();
	static void RemoveMenuEntry();

private:

	static void OnConstructMenu(FToolMenuSection& MenuSection);
	static void OnExecuteAction(const FToolMenuContext& MenuContext);
};

#endif
