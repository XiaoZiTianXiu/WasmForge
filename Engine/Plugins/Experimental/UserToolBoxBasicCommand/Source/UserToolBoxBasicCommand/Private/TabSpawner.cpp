// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "TabSpawner.h"
#include "Framework/Docking/TabManager.h"
UTabSpawner::UTabSpawner()
{
	Name="Tab Spawner";
	Tooltip="Allow you to spawn any tab by name";
	Category="Utility";
}

void UTabSpawner::Execute()
{
	FGlobalTabmanager::Get()->TryInvokeTab(TabName);
}
