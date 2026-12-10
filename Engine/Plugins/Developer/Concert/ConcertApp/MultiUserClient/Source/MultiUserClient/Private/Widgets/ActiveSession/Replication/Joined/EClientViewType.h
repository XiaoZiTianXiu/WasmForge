// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::MultiUserClient::Replication
{
	/** Describes a type of view that is being displayed in SReplicationJoinedView and can get selected by the combo button. */
	enum class EClientViewType 
	{
		// When changing this enum, make sure to update the slot order of SReplicationJoinedView's widget switcher
		AllClients = 0,
		LocalClient = 1,
		RemoteClient = 2
	};
}