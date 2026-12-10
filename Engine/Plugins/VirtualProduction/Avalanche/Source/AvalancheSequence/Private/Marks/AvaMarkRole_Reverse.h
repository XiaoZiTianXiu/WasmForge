// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Marks/AvaMarkRole.h"

class FAvaMarkRole_Reverse : public FAvaMarkRole
{
public:
	virtual ~FAvaMarkRole_Reverse() override = default;

	//~ Begin FAvaMarkRole
	virtual EAvaMarkRole GetRole() const override { return EAvaMarkRole::Reverse; }
	virtual EAvaMarkRoleReply Execute() override;
	//~ End FAvaMarkRole
};
