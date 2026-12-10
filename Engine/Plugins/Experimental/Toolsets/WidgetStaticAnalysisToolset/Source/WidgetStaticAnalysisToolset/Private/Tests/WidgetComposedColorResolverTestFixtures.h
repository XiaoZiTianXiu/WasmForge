// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/TextBlock.h"
#include "WidgetComposedColorResolverTestFixtures.generated.h"

/** Test-only native UTextBlock subclass, standing in for style-driven subclasses such as CommonUI's text block. */
UCLASS()
class UWidgetComposedColorResolverTestTextBlock : public UTextBlock
{
	GENERATED_BODY()
};
