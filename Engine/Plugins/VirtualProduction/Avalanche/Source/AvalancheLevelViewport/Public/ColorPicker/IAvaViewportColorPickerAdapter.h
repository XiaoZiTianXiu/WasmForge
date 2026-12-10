// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class AActor;
struct FAvaColorChangeData;

struct IAvaViewportColorPickerAdapter
{
	virtual ~IAvaViewportColorPickerAdapter() = default;

	virtual bool GetColorData(const AActor& InActor, FAvaColorChangeData& OutColorData) const = 0;

	virtual void SetColorData(AActor& InActor, const FAvaColorChangeData& InColorData) const = 0;
};
