// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Session/History/SSessionHistoryWrapper.h"
#include "Session/History/AbstractSessionHistoryController.h"
#include "Session/History/SSessionHistory.h"

void SSessionHistoryWrapper::Construct(const FArguments& InArgs, TSharedRef<FAbstractSessionHistoryController> InController)
{
	Controller = InController;
	ChildSlot
	[
		Controller->GetSessionHistory()
	];
}
