// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetRegistrarImpl.h"

#include "ToolsetRegistry/UToolsetRegistry.h"

namespace UE::ToolsetRegistry
{
	bool FToolsetRegistrarImpl::RegisterToolsetClass(UClass* ProviderClass)
	{
		UToolsetRegistry::RegisterToolsetClass(ProviderClass);
		return UToolsetRegistry::IsToolsetClassRegistered(ProviderClass);
	}

	void FToolsetRegistrarImpl::UnregisterToolsetClass(UClass* ProviderClass)
	{
		UToolsetRegistry::UnregisterToolsetClass(ProviderClass);
	}
}
