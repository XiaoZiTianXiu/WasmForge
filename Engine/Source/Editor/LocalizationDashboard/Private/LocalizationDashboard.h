// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SlateFwd.h"

class SLocalizationDashboard;
class ULocalizationTarget;

class FLocalizationDashboard
{
public:
	static FLocalizationDashboard* Get();
	static void Initialize();
	static void Terminate();
	void Show();
	TWeakPtr<SDockTab> ShowTargetEditorTab(ULocalizationTarget* const LocalizationTarget);

private:
	FLocalizationDashboard();
	~FLocalizationDashboard();
	void RegisterTabSpawner();
	void UnregisterTabSpawner();
	
private:
	static const FName TabName;
	static FLocalizationDashboard* Instance;
	TSharedPtr<SLocalizationDashboard> LocalizationDashboardWidget;
};
