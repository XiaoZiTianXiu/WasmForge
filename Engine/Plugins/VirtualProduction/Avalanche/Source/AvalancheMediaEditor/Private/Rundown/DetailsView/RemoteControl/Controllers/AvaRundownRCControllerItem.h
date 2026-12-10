// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailTreeNode.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtrTemplatesFwd.h"

class ITableRow;
class SAvaRundownRCControllerPanel;
class STableViewBase;
class URCController;
struct FAvaPlayableRemoteControlPresetInfo;

class FAvaRundownRCControllerItem : public TSharedFromThis<FAvaRundownRCControllerItem>
{
public:
	FAvaRundownRCControllerItem(int32 InInstanceIndex, FName InAssetName, URCController* InController, const TSharedRef<IDetailTreeNode>& InTreeNode, const FAvaPlayableRemoteControlPresetInfo& InPresetInfo);
	
	TSharedRef<ITableRow> CreateWidget(TSharedRef<SAvaRundownRCControllerPanel> InControllerPanel, const TSharedRef<STableViewBase>& InOwnerTable) const;

	FText GetDisplayName() const { return DisplayNameText; }
	FText GetDescriptionText() const { return DescriptionText; }
	FText GetToolTipText() const { return ToolTipText; }
	const FNodeWidgets& GetNodeWidgets() const { return NodeWidgets; }
	
	int32 GetInstanceIndex() const { return InstanceIndex; }
	int32 GetDisplayIndex() const { return DisplayIndex; }
	FName GetAssetName() const { return AssetName; }

	URCController* GetController() const;

	/** Executes the behaviors of the controller that this item references */
	void ExecuteController() const;

private:
	int32 InstanceIndex = 0;
	int32 DisplayIndex = 0;
	FName AssetName;
	FText DisplayNameText;
	FText DescriptionText;
	FText ToolTipText;
	FNodeWidgets NodeWidgets;

	TWeakObjectPtr<URCController> ControllerWeak;
};
