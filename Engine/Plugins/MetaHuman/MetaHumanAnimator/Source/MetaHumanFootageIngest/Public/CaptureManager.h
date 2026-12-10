// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SlateFwd.h"

class SCaptureManagerWidget;
class UMetaHumanCaptureSource;
class SWidget;

class UE_DEPRECATED(5.7, "MetaHumanAnimator/MetaHumanFootageIngest is deprecated. This functionality is now available in the CaptureManager module")
	FCaptureManager : public TSharedFromThis<SWidget> // Enables 'this->AsShared()'
{
public:
	static FCaptureManager* Get();
	static void Initialize();
	static void Terminate();
	void Show();

	TWeakPtr<SDockTab> ShowMonitoringTab(UMetaHumanCaptureSource* CaptureSource); //TODO: add parameter to determine which tab should be shown

private:

	void OnCaptureManagerTabClosed(TSharedRef<class SDockTab> ClosedTab);
	bool OnCanCloseCaptureTab();
	void OnMapOpened(const FString& FileName, bool bAsTemplate);

	FCaptureManager();
	~FCaptureManager();
	void RegisterTabSpawner();
	void UnregisterTabSpawner();

private:
	static FCaptureManager* Instance;
	TSharedPtr<SCaptureManagerWidget> CaptureManagerWidget;

	TSharedPtr<class FCaptureManagerCommands> Commands;
	FDelegateHandle OnMapOpenedDelegateHandle;
};
