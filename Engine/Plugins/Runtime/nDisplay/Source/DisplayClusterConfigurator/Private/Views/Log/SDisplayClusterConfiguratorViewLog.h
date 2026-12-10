// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "Views/SDisplayClusterConfiguratorViewBase.h"

#include "EditorUndoClient.h"

class FDisplayClusterConfiguratorBlueprintEditor;
class SWidget;

class SDisplayClusterConfiguratorViewLog
	: public SDisplayClusterConfiguratorViewBase
	, public FEditorUndoClient
{

public:
	SLATE_BEGIN_ARGS(SDisplayClusterConfiguratorViewLog)
	{}

	SLATE_END_ARGS()

public:
	SDisplayClusterConfiguratorViewLog()
	{}

	~SDisplayClusterConfiguratorViewLog();

	void Construct(const FArguments& InArgs, const TSharedRef<FDisplayClusterConfiguratorBlueprintEditor>& InToolkit, const TSharedRef<SWidget>& InListingWidget);

private:
	TSharedPtr<SWidget> LogListingWidget;
};