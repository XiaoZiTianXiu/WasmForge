// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestSceneProvider.h"
#include "DirectLink/DatasmithSceneReceiver.h"


bool FTestSceneProvider::CanOpenNewConnection(const FSourceInformation& Source)
{
	static bool tmp = true;
	return tmp;
}


TSharedPtr<DirectLink::ISceneReceiver> FTestSceneProvider::GetSceneReceiver(const FSourceInformation& Source)
{
	if (const auto* ElementPtr = SceneReceivers.Find(Source.Id))
	{
		return *ElementPtr;
	}

	return SceneReceivers.Add(Source.Id, MakeShared<FDatasmithSceneReceiver>());
}

