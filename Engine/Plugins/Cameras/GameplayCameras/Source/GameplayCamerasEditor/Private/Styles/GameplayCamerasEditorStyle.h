// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::Cameras
{

/**
 * Implements the visual style of the gameplay cameras editors.
 */
class FGameplayCamerasEditorStyle final : public FSlateStyleSet
{
public:
	
	FGameplayCamerasEditorStyle();
	virtual ~FGameplayCamerasEditorStyle();

	static TSharedRef<FGameplayCamerasEditorStyle> Get();

private:

	static TSharedPtr<FGameplayCamerasEditorStyle> Singleton;
};

}  // namespace UE::Cameras

