// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsTypedElementBridge/TedsTypedElementBridgeCapabilities.h"
#include "TedsTypedElementBridge/TedsTypedElementBridgeQueries.h"

#include "HAL/IConsoleManager.h"

namespace UE::Editor::DataStorage::Compatibility
{
	FOnTypedElementBridgeEnabled& OnTypedElementBridgeEnabled()
	{
		static FOnTypedElementBridgeEnabled OnBridgeEnabled;
		return OnBridgeEnabled;
	}

	bool IsTypedElementBridgeEnabled()
	{
		return UTypedElementBridgeDataStorageFactory::IsEnabled();
	}
} // namespace UE::Editor::DataStorage::Compatibility
