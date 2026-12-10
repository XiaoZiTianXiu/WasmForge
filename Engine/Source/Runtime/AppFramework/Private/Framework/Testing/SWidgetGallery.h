// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

#if !UE_BUILD_SHIPPING

/** @return a new Drag and Drop test widget */
TSharedRef<SWidget> MakeWidgetGallery();

#endif // #if !UE_BUILD_SHIPPING
