// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Handlers/UAFBranchWindowNotifyHandler.h"

#include "Notifies/UAFBranchWindowNotifyState.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBranchWindowNotifyHandler)

UUAFBranchWindowNotifyHandler::UUAFBranchWindowNotifyHandler(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetNotifyClass(UUAFBranchWindowNotifyState::StaticClass());

	// Don't filter by class. We want to support being in multiple branch windows with different tags
	SetFilterMode(EUAFNotifyFilterMode::FireAll);

	// Support prediction.
	SetShouldPredictNotify(true);
}
