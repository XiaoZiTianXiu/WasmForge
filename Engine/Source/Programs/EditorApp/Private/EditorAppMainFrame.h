// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Interfaces/IEditorMainFrameProvider.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class SWindow;

// Registered before EditorInit so the stock editor boot seeds the app's root window instead of the level editor layout.
class FEditorAppMainFrame : public IEditorMainFrameProvider
{
public:
	// InMainMenu names the app's menu bar, a tool menu one of its plugins registers; none leaves the window without one.
	// InAppName is the app's name without the project it has open, which the Windows taskbar shows and pins.
	FEditorAppMainFrame(const FText& InWindowTitle, FName InLayoutName, const TArray<FString>& InRequiredTabs, FName InMainMenu, const FString& InAppName);
	virtual ~FEditorAppMainFrame() override;

	// Owns a modular feature registration released in the destructor.
	FEditorAppMainFrame(const FEditorAppMainFrame&) = delete;
	FEditorAppMainFrame& operator=(const FEditorAppMainFrame&) = delete;

	// Docks the app's layout into the root window EditorInit created through this provider, and again whenever
	// the main frame is rebuilt (Window > Load Layout recreates it with this provider's empty content).
	TSharedPtr<SWindow> InstallLayout();

	virtual bool IsRequestingMainFrameControl() const override;
	virtual FMainFrameWindowOverrides GetDesiredWindowConfiguration() const override;
	virtual TSharedRef<SWidget> CreateMainFrameContentWidget() const override;

private:
	void HandleMainFrameCreated(TSharedPtr<SWindow> RootWindow, bool bIsRunningStartupDialog);

	FText WindowTitle;
	FName LayoutName;
	TArray<FString> RequiredTabs;
	FName MainMenu;
	FString AppName;
	FDelegateHandle MainFrameCreatedHandle;
};
