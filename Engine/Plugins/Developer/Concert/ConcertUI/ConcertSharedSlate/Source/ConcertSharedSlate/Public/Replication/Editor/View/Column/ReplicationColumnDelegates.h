// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IReplicationTreeColumn.h"

namespace UE::ConcertSharedSlate
{
	template<typename TTreeItemType>
	struct TReplicationColumnDelegates
	{
		DECLARE_DELEGATE_RetVal(TSharedRef<IReplicationTreeColumn<TTreeItemType>>, FCreateColumn);
	};
}
