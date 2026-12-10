// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorPerformanceModule.h"
#include "Framework/Commands/Commands.h"
#include "Widgets/Docking/SDockTab.h"

class FUICommandInfo;
class SBorder;
class SWidget;

class FEditorDiagnosticsCommands : public TCommands<FEditorDiagnosticsCommands>
{
public:
	FEditorDiagnosticsCommands();

	// TCommand<> interface
	virtual void RegisterCommands() override;
	// End of TCommand<> interface

public:
	TSharedPtr<FUICommandInfo> SetShowActivityMonitor;
	TSharedPtr<FUICommandInfo> SetShowStalls;
	TSharedPtr<FUICommandInfo> SetShowCrashes;
};

class SEditorDiagnosticsTab : public SDockTab
{
public:
	void Construct(const FArguments& InArgs);

protected:
	TSharedRef<SWidget> CreateToolBar();

	TSharedRef<SWidget> CreateActivityMonitorPanel();
	TSharedRef<SWidget> CreateStallLogPanel();
	TSharedRef<SWidget> CreateCrashesLogPanel();

	void SetShowActivityMonitor();
	void SetShowStalls();
	void SetShowCrashes();

private:
	TWeakPtr<SBorder> ContentBorder;
	TWeakPtr<FUICommandInfo> SelectedCommand;
};
