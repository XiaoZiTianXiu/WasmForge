// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

namespace UE::Cook
{

class ICookOnTheFlyNetworkServer;
class ICookOnTheFlyRequestManager;
class ICookOnTheFlyServer;

TUniquePtr<ICookOnTheFlyRequestManager> MakeNetworkFileCookOnTheFlyRequestManager(ICookOnTheFlyServer& CookOnTheFlyServer,
	TSharedRef<ICookOnTheFlyNetworkServer> NetworkServer);

} // namespace UE::Cook
