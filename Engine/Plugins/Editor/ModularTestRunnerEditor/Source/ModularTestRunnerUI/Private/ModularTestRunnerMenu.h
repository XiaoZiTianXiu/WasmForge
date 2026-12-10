// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

#if WITH_MODULAR_TEST_RUNNER

class FTestItemBase;

class FModularTestRunnerMenu
{
public:
	DECLARE_DELEGATE_OneParam(FOnMountPlugins, const TArray<TSharedPtr<FTestItemBase>>&);
	DECLARE_DELEGATE_OneParam(FOnUnmountPlugins, const TArray<TSharedPtr<FTestItemBase>>&);

	static TSharedPtr<SWidget> BuildMenuForItem(const TSharedRef<FTestItemBase>& Item, const TArray<TSharedPtr<FTestItemBase>>& MountableSelection, const FOnMountPlugins& OnMountPlugins, const TArray<TSharedPtr<FTestItemBase>>& UnmountableSelection, const FOnUnmountPlugins& OnUnmountPlugins);
};

#endif
