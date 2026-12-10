// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertSyncServerArchivedSession.h"
#include "ConcertSyncSessionDatabase.h"

FConcertSyncServerArchivedSession::FConcertSyncServerArchivedSession(const FString& InSessionRootPath, const FConcertSessionInfo& InSessionInfo)
	: SessionRootPath(InSessionRootPath)
	, SessionInfo(InSessionInfo)
	, SessionDatabase(MakeUnique<FConcertSyncSessionDatabase>())
{
	SessionDatabase->Open(SessionRootPath);
}

FConcertSyncServerArchivedSession::~FConcertSyncServerArchivedSession()
{
	SessionDatabase->Close();
	SessionDatabase.Reset();
}

bool FConcertSyncServerArchivedSession::IsValidSession() const
{
	return SessionDatabase->IsValid();
}
