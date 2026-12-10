// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Editors/ObjectTreeGraphConfig.h"
#include "Toolkits/AssetEditorMode.h"

class UCameraAsset;
class UEdGraphNode;
struct FFindInObjectTreeGraphSource;

namespace UE::Cameras
{

class FCameraRigTransitionEditorToolkitBase;

class FCameraSharedTransitionsAssetEditorMode
	: public FAssetEditorMode
{
public:

	static FName ModeName;

	FCameraSharedTransitionsAssetEditorMode(UCameraAsset* InCameraAsset);

	void OnGetGraphsToSearch(TArray<FFindInObjectTreeGraphSource>& OutSources);
	void JumpToNode(UEdGraphNode* InNode, FName InPinName);
	bool JumpToObject(UObject* InObject, FName InPropertyName);

protected:

	virtual void OnActivateMode(const FAssetEditorModeActivateParams& InParams) override;
	virtual void OnDeactivateMode(const FAssetEditorModeDeactivateParams& InParams) override;

private:

	UCameraAsset* CameraAsset;

	TSharedPtr<FCameraRigTransitionEditorToolkitBase> Impl;

	FObjectTreeGraphConfig TransitionGraphConfig;

	bool bInitializedToolkit = false;
};

}  // namespace UE::Cameras

