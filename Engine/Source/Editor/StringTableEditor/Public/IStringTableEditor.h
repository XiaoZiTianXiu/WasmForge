// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Toolkits/AssetEditorToolkit.h"

/** String Table Editor public interface */
class IStringTableEditor : public FAssetEditorToolkit
{
public:
	/**
	 * Notify the String Table editor that it needs to refresh due to an external String Table change.
	 */
	virtual void RefreshStringTableEditor(const FString& NewSelection = FString()) = 0;
};
