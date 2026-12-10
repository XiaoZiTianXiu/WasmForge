// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Foundation.h"

class FStoreSettings;

////////////////////////////////////////////////////////////////////////////////
class FStoreService
{
public:
							~FStoreService() = default;
	static FStoreService*	Create(FStoreSettings* Desc, struct FInstanceInfo* InstanceInfo);
	void					operator delete (void* Addr);
	uint32					GetPort() const;
	uint32					GetRecorderPort() const;
	bool					ShutdownIfNoConnections();

private:
							FStoreService() = default;
							FStoreService(const FStoreService&) = delete;
							FStoreService(const FStoreService&&) = delete;
	void					operator = (const FStoreService&) = delete;
	void					operator = (const FStoreService&&) = delete;
};

/* vim: set noexpandtab : */
