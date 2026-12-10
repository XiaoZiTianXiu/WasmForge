// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ScopedSessionDatabase.h"

namespace UE::ConcertSyncTests
{
	class FScopedSessionDatabaseWithEndpoint : public FScopedSessionDatabase
	{
		const FGuid EndpointID;
	public:

		FScopedSessionDatabaseWithEndpoint(FAutomationTestBase& Test)
			: FScopedSessionDatabase(Test)
			, EndpointID(FGuid::NewGuid())
		{
			FConcertSyncEndpointData EndpointData;
			EndpointData.ClientInfo.Initialize();
			if (!SetEndpoint(EndpointID, EndpointData))
			{
				Test.AddError(FString::Printf(TEXT("Test may be faulty because endpoint could not be set: %s"), *GetLastError()));
			}
		}

		const FGuid& GetEndpoint() const { return EndpointID; }
	};
}
