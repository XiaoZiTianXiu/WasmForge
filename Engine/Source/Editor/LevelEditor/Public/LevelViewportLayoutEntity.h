// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"
#include "LevelViewportLayout.h"

#define UE_API LEVELEDITOR_API

class FLevelEditorViewportClient;
class SLevelViewport;

class FLevelViewportLayoutEntity : public ILevelViewportLayoutEntity
{
public:

	UE_API FLevelViewportLayoutEntity(TSharedPtr<SAssetEditorViewport> InLevelViewport);
	UE_API virtual TSharedRef<SWidget> AsWidget() const override;
	UE_API virtual TSharedPtr<SLevelViewport> AsLevelViewport() const override;

	UE_API virtual bool IsPlayInEditorViewportActive() const override;

	UE_API virtual void RegisterGameViewportIfPIE() override;
	UE_API virtual void SetKeyboardFocus() override;
	UE_API virtual void OnLayoutDestroyed() override;
	UE_API virtual void SaveConfig(const FString& ConfigSection) override;
	UE_API virtual FLevelEditorViewportClient& GetLevelViewportClient() const override;
	UE_API virtual FName GetType() const override;
	UE_API virtual void TakeHighResScreenShot() const override;

protected:

	/** This entity's level viewport */
	TSharedRef<SLevelViewport> LevelViewport;
};

#undef UE_API
