// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Online/OnlineMeta.h"

namespace UE::Online { struct FOperationConfig; }
namespace UE::Online::Meta { template <typename StructType> struct TStructDetails; }

namespace UE::Online::Meta {

BEGIN_ONLINE_STRUCT_META(FOperationConfig)
	ONLINE_STRUCT_FIELD(FOperationConfig, CacheExpiration),
	ONLINE_STRUCT_FIELD(FOperationConfig, CacheExpirySeconds),
	ONLINE_STRUCT_FIELD(FOperationConfig, bCacheError)
END_ONLINE_STRUCT_META()

/* UE::Online::Meta*/ }
