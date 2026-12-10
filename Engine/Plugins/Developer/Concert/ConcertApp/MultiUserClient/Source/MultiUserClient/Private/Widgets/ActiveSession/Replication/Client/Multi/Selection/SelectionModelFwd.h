// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISelectionModel.h"

namespace UE::MultiUserClient::Replication
{
	class FOfflineClient;
	class FOnlineClient;
	struct FClientItem;
	
	using IOfflineClientSelectionModel = ISelectionModel<FOfflineClient>;
	using IOnlineClientSelectionModel = ISelectionModel<FOnlineClient>;
}
