// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Online/LobbiesCommonTypes.h"

namespace UE::Online {

class IAuth;
class FLobbiesCommon;
struct FLobbyEvents;

#if LOBBIES_FUNCTIONAL_TEST_ENABLED

TOnlineAsyncOpHandle<FFunctionalTestLobbies> RunLobbyFunctionalTest(IAuth& AuthInterface, FLobbiesCommon& LobbiesCommon, FLobbyEvents& LobbyEvents);

#endif // LOBBIES_FUNCTIONAL_TEST_ENABLED

/* UE::Online */ }
