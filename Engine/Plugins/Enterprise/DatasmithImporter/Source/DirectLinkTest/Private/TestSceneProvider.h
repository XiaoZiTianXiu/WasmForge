// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DirectLinkCommon.h"
#include "DirectLinkConnectionRequestHandler.h"


class FDatasmithSceneReceiver;

class FTestSceneProvider : public DirectLink::IConnectionRequestHandler
{
public:
	virtual bool CanOpenNewConnection(const FSourceInformation& Source) override;
	virtual TSharedPtr<DirectLink::ISceneReceiver> GetSceneReceiver(const FSourceInformation& Source) override;

	TMap<FGuid, TSharedPtr<FDatasmithSceneReceiver>> SceneReceivers;
};
