// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"

class SWidget;
class UClass;

namespace UE::Cameras
{

class FAssetTypeMenuOverlayHelper
{
public:

	static TSharedRef<SWidget> CreateMenuOverlay(UClass* InAssetType);
};

}  // namespace UE::Cameras

