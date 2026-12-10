// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaMaterialBridgeContext.h"

namespace UE::Ava
{

/** Additional options when applying/storing material container state  */
struct FMaterialBridgeStoreStateOptions : public FMaterialBridgeBaseOptions
{
};

/** Short-lived context information when storing the state of a material container */
class FMaterialBridgeStoreStateContext : public TMaterialBridgeContext<FMaterialBridgeStoreStateContext>
{
public:
	using TMaterialBridgeContext<FMaterialBridgeStoreStateContext>::TMaterialBridgeContext;
};

} // UE::Ava
