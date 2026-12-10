// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RCBehaviourBindModel.h"

#include "Behaviour/Builtin/Bind/RCBehaviourBind.h"
#include "SRCBehaviourBind.h"
#include "UI/Action/Bind/RCActionBindModel.h"
#include "UI/Action/SRCActionPanel.h"
#include "UI/Action/SRCActionPanelList.h"

#define LOCTEXT_NAMESPACE "FRCBehaviourBindModel"

FRCBehaviourBindModel::FRCBehaviourBindModel(URCBehaviourBind* BindBehaviour, const TSharedPtr<SRemoteControlPanel> InRemoteControlPanel)
	: FRCBehaviourModel(BindBehaviour, InRemoteControlPanel)
	, BindBehaviourWeakPtr(BindBehaviour)
{
}

bool FRCBehaviourBindModel::HasBehaviourDetailsWidget()
{
	return true;
}

TSharedRef<SWidget> FRCBehaviourBindModel::GetBehaviourDetailsWidget()
{
	return SAssignNew(BehaviourDetailsWidget, SRCBehaviourBind, SharedThis(this));
}

TSharedPtr<SRCLogicPanelListBase> FRCBehaviourBindModel::GetActionsListWidget(TSharedRef<SRCActionPanel> InActionPanel)
{
	return SNew(SRCActionPanelList<FRCActionBindModel>, InActionPanel, SharedThis(this));
}

URCBehaviourBind* FRCBehaviourBindModel::GetBindBehaviour() const
{
	return Cast<URCBehaviourBind>(GetBehaviour());
}

#undef LOCTEXT_NAMESPACE