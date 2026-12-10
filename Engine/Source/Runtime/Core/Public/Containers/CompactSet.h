// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#define UE_TCOMPACT_SET_FORCE_ARRAY_VIEW // always enabled for explicitly typed compact sets
#define UE_TCOMPACT_SET TCompactSet
#include "CompactSet.h.inl"
#undef UE_TCOMPACT_SET
#undef UE_TCOMPACT_SET_FORCE_ARRAY_VIEW