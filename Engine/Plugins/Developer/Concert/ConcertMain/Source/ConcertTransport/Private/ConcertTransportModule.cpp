// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IConcertTransportModule.h"
#include "ConcertLocalEndpoint.h"

/**
* Implements the endpoint provider
*/
class FConcertEndpointProvider : public IConcertEndpointProvider
{
public:
	virtual TSharedPtr<IConcertLocalEndpoint> CreateLocalEndpoint(const FString& InEndpointFriendlyName, const FConcertEndpointSettings& InEndpointSettings, const FConcertTransportLoggerFactory& InLogFactory) const override
	{
		return MakeShared<FConcertLocalEndpoint>(InEndpointFriendlyName, InEndpointSettings, InLogFactory);
	}
};

/** Implement the ConcertTransport module interface */
class FConcertTransportModule : public IConcertTransportModule
{
public:
	virtual TSharedPtr<IConcertEndpointProvider> CreateEndpointProvider() const override
	{
		LLM_SCOPE_BYNAME(TEXT("Concert/ConcertTransport"));
		return MakeShared<FConcertEndpointProvider>();
	}
};

IMPLEMENT_MODULE(FConcertTransportModule, ConcertTransport);
