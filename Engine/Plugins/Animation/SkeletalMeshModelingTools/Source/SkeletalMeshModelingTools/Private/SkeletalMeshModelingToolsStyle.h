// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"


class FSkeletalMeshModelingToolsStyle
    : public FSlateStyleSet
{
public:
	static FSkeletalMeshModelingToolsStyle& Get();

protected:
	friend class FSkeletalMeshModelingToolsModule;

	static void Register();
	static void Unregister();

private:
	FSkeletalMeshModelingToolsStyle();
};
