// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertSyncSessionDatabase.h"

#include "ConcertSyncSessionTypes.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

namespace UE::ConcertSyncTests
{
	class FScopedSessionDatabase : public FConcertSyncSessionDatabase
	{
		FAutomationTestBase& Test;
		const FString TestSessionPath_Server = FPaths::ProjectIntermediateDir() / TEXT("ConcertDatabaseTest_Server");
	public:

		FScopedSessionDatabase(FAutomationTestBase& Test)
			: Test(Test)
		{
			Open(TestSessionPath_Server);
		}

		~FScopedSessionDatabase()
		{
			if (IsValid() && !Close())
			{
				Test.AddError(TEXT("Failed to close server database"));
			}
			IFileManager::Get().DeleteDirectory(*TestSessionPath_Server, false, true);
		}
	};
}
