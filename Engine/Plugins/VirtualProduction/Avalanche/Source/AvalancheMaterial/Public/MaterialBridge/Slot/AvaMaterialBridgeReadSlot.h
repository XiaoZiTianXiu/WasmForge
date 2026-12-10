// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaMaterialBridgeSlot.h"

#define UE_API AVALANCHEMATERIAL_API


namespace UE::Ava
{

/** Short-lived representation of an accessed material slot for read */
class FMaterialBridgeReadSlot : public FMaterialBridgeSlot
{
public:
	using FMaterialBridgeSlot::FMaterialBridgeSlot;
};

} // UE::Ava

#undef UE_API
