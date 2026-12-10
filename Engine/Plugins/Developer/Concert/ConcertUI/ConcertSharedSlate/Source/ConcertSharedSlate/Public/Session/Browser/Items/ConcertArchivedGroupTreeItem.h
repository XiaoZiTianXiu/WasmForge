// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ConcertGroupTreeItem.h"

/** Groups archived sessions */
class FConcertArchivedGroupTreeItem : public FConcertGroupTreeItem
{
	using Super = FConcertGroupTreeItem;
public:
	
	FConcertArchivedGroupTreeItem(FGetSessions GetSessionsFunc)
		: Super(MoveTemp(GetSessionsFunc), { FConcertSessionTreeItem::EType::ArchivedSession, FConcertSessionTreeItem::EType::RestoreSession })
	{}
};
