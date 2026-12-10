// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"
#include "Templates/SharedPointer.h"

class FDisplayClusterConfiguratorBlueprintEditor;
class FExtender;
class FToolBarBuilder;

class FDisplayClusterConfiguratorToolbar : public TSharedFromThis<FDisplayClusterConfiguratorToolbar> {
public:
	FDisplayClusterConfiguratorToolbar(TSharedPtr<FDisplayClusterConfiguratorBlueprintEditor> InEditor)
		: Editor(InEditor) {
	}

	void AddModesToolbar(TSharedPtr<FExtender> Extender);

protected:
	void FillModesToolbar(FToolBarBuilder& ToolbarBuilder);
	TSharedRef<SWidget> GenerateExportMenu();

	FText GetExportPath() const;

protected:
	TWeakPtr<FDisplayClusterConfiguratorBlueprintEditor> Editor;
};
