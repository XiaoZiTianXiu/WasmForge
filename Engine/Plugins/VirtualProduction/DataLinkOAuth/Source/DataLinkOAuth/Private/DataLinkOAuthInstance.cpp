// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkOAuthInstance.h"
#include "DataLinkOAuthSubsystem.h"

FDataLinkNodeOAuthInstance::~FDataLinkNodeOAuthInstance()
{
	StopListening();
}

void FDataLinkNodeOAuthInstance::StopListening()
{
	if (ListenHandle.IsValid())
	{
		if (UDataLinkOAuthSubsystem* const OAuthSubsystem = UDataLinkOAuthSubsystem::Get())
        {
        	OAuthSubsystem->UnregisterListenInstance(ListenHandle);
        }
	}
	ListenHandle.Reset();	
}
