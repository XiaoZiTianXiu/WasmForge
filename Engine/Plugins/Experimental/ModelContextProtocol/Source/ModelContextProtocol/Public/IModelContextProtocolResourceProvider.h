// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "Delegates/Delegate.h"

#define UE_API MODELCONTEXTPROTOCOL_API

struct FModelContextProtocolResource;
struct FModelContextProtocolResourceDescriptorList;

/**
 * Abstract interface for exposing MCP (Anthropic's Model Context Protocol) resources.
 * 
 * Resource providers must be registered via IModelContextProtocolModule::GetChecked().AddResourceProvider(MyProvider)
 *
 * @see https://modelcontextprotocol.io/specification/2025-06-18/server/resources
 */
struct IModelContextProtocolResourceProvider : TSharedFromThis<IModelContextProtocolResourceProvider>
{
	UE_API virtual ~IModelContextProtocolResourceProvider();
	
	/** List all resources this provider currently advertises. */
	virtual void ListResources(FModelContextProtocolResourceDescriptorList& OutResourceDescriptors) const = 0;

	/** Override for resources this provider owns but does not advertise. The default checks listed descriptors. */
	UE_API virtual bool CanReadResource(const FString& Uri) const;

	/** Read a resource or return an error message. */
	virtual TValueOrError<FModelContextProtocolResource, FString> ReadResource(const FString& Uri) const = 0;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnResourceChanged, const FString&);

	/** Bind, unbind, and broadcast on the game thread. Worker producers must post a URI through a weak provider reference. */
	FOnResourceChanged& OnResourceChanged() { return ResourceChanged; }

private:
	FOnResourceChanged ResourceChanged;
};

#undef UE_API
