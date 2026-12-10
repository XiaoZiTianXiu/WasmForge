// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/NonNullPointer.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "Toolkits/AssetEditorToolkit.h"

class IHierarchyTable;

namespace UE::UAF
{

class FBlendMaskEditorToolkit_Skeleton : public FAssetEditorToolkit
{
public:
	void InitEditor(TNonNullPtr<UUAFSkeletonBlendMask> InBlendMask);

	// Begin FAssetEditorToolkit
	void OnClose() override;

	void RegisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;
	void UnregisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;

	FName GetToolkitFName() const override { return "BlendMaskEditor"; }
	FText GetBaseToolkitName() const override;
	FString GetWorldCentricTabPrefix() const override { return "Blend Mask "; }
	FLinearColor GetWorldCentricTabColorScale() const override { return {}; }
	// End FAssetEditorToolkit

private:
	void OnSkeletonHierarchyChanged();

	void ExtendToolbar();

	TObjectPtr<UUAFSkeletonBlendMask> BlendMask;

	TSharedPtr<IHierarchyTable> HierarchyTableWidgetInterface;
};

}