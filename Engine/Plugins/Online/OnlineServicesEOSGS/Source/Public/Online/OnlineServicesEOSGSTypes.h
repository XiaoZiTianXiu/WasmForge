// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EOSSharedTypes.h"

#include "Online/OnlineErrorEpicCommon.h"

#define LOBBIESEOSGS_LOBBY_ID_OVERRIDE_ATTRIBUTE_KEY TEXT("LOBBY_ID_OVERRIDE")

namespace UE::Online {

// Shared attribute key used by both Sessions and Lobbies to override the default ProductName|BuildId BucketId.
inline const FName EOSGS_BUCKET_ID_ATTRIBUTE_KEY = TEXT("EOSGS_BUCKET_ID_ATTRIBUTE_KEY");

/* UE::Online */ }
