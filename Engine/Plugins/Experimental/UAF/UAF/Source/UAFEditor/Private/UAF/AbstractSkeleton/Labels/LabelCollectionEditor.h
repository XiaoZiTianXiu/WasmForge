// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/NonNullPointer.h"
#include "Toolkits/AssetEditorToolkit.h"

class UAbstractSkeletonLabelCollection;

namespace UE::UAF::Editor
{
	class FLabelCollectionEditorToolkit : public FAssetEditorToolkit
	{
	public:
		void InitEditor(TNonNullPtr<UAbstractSkeletonLabelCollection> InLabelCollection);

		// Begin FAssetEditorToolkit
		void RegisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;
		void UnregisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;

		FName GetToolkitFName() const override { return "AbstractSkeletonLabelCollectionEditor"; }
		FText GetBaseToolkitName() const override { return INVTEXT("Abstract Skeleton Label Collection Editor"); }
		FString GetWorldCentricTabPrefix() const override { return "Abstract Skeleton Label Collection Editor "; }
		FLinearColor GetWorldCentricTabColorScale() const override { return {}; }
		// End FAssetEditorToolkit

	private:
		TSharedRef<SDockTab> SpawnPropertiesTab(const FSpawnTabArgs& Args);

		TWeakObjectPtr<UAbstractSkeletonLabelCollection> LabelCollection;
	};
}