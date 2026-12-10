// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "IAvaTransitionViewModelRegistry.h"
#include "Templates/SharedPointer.h"
#include "TickableEditorObject.h"

class IAvaTransitionTickableExtension;

/** Registry containing all View Models that are tickable */
struct FAvaTransitionTickableViewModelRegistry : IAvaTransitionViewModelRegistry, FTickableEditorObject
{
	//~ Begin IAvaTransitionViewModelRegistry
	virtual void RegisterViewModel(const TSharedRef<FAvaTransitionViewModel>& InViewModel) override;
	virtual void Refresh() override;
	//~ End IAvaTransitionViewModelRegistry

	//~ Begin FTickableEditorObject
	virtual TStatId GetStatId() const override;
	virtual void Tick(float InDeltaTime) override;
	//~ End FTickableEditorObject

private:
	TArray<TWeakPtr<IAvaTransitionTickableExtension>> TickablesWeak;
};
