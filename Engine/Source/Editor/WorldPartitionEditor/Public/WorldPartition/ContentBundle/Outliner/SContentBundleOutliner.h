// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SSceneOutliner.h"

class FContentBundleEditor;

class SContentBundleOutliner : public SSceneOutliner
{
public:
	void Construct(const FArguments& InArgs, const FSceneOutlinerInitializationOptions& InitOptions)
	{
		SSceneOutliner::Construct(InArgs, InitOptions);
	}

	SContentBundleOutliner() {}
	virtual ~SContentBundleOutliner() = default;

	void SelectContentBundle(const TWeakPtr<FContentBundleEditor>& ContentBundle);
};
