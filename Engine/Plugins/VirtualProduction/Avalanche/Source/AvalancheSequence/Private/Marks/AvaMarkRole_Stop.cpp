// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaMarkRole_Stop.h"
#include "AvaSequence.h"

EAvaMarkRoleReply FAvaMarkRole_Stop::Execute()
{
	Context->JumpToSelf();
	Context->Pause();
	return EAvaMarkRoleReply::Executed;
}
