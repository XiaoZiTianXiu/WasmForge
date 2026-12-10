// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EaseCurveTool.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"

class FUICommandList;
class SWidget;
class UToolMenu;

namespace UE::EaseCurveTool
{

class FEaseCurveToolContextMenu : public TSharedFromThis<FEaseCurveToolContextMenu>
{
public:
	FEaseCurveToolContextMenu(const TWeakPtr<FUICommandList>& InCommandListWeak
		, const TWeakPtr<FEaseCurveTool>& InWeakTool, const EEaseCurveToolHost InHost);

	TSharedRef<SWidget> GenerateWidget();

protected:
	void PopulateContextMenuSettings(UToolMenu* const InToolMenu);

	TOptional<int32> GetGraphSize() const;
	void HandleGraphSizeChanged(const int32 InNewValue);
	void HandleGraphSizeCommitted(const int32 InNewValue, const ETextCommit::Type InCommitType);

	TOptional<int32> GetGridSize() const;
	void HandleGridSizeChanged(const int32 InNewValue);
	void HandleGridSizeCommitted(const int32 InNewValue, const ETextCommit::Type InCommitType);

	TWeakPtr<FUICommandList> CommandListWeak;

	TWeakPtr<FEaseCurveTool> WeakTool;

	/** The host the tool this menu belongs to was built for. The tab sizes the tool itself. */
	EEaseCurveToolHost Host = EEaseCurveToolHost::Sidebar;
};

} // namespace UE::EaseCurveTool
