// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

namespace UE::Editor::DataStorage::Compatibility
{
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnTypedElementBridgeEnabled, bool /*bEnabled*/);

	TEDSTYPEDELEMENTBRIDGE_API FOnTypedElementBridgeEnabled& OnTypedElementBridgeEnabled();
	TEDSTYPEDELEMENTBRIDGE_API bool IsTypedElementBridgeEnabled();
} // namespace UE::Editor::DataStorage::Compatibility
