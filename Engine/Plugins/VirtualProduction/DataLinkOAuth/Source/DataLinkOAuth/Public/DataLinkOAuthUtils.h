// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Templates/SharedPointerFwd.h"

class FJsonObject;

namespace UE::DataLinkOAuth
{
	DATALINKOAUTH_API TSharedPtr<FJsonObject> ResponseStringToJsonObject(FStringView InResponseString);
}
