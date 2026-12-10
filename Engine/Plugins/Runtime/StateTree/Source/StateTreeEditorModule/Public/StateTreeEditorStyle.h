// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeStyle.h"

#define UE_API STATETREEEDITORMODULE_API

enum class EStateTreeStateSelectionBehavior : uint8;
enum class EStateTreeStateType : uint8;

class ISlateStyle;

class FStateTreeEditorStyle : public FStateTreeStyle
{
public:
	static UE_API FStateTreeEditorStyle& Get();

	static UE_API const FSlateBrush* GetBrushForSelectionBehaviorType(EStateTreeStateSelectionBehavior InSelectionBehavior, bool bInHasChildren, EStateTreeStateType InStateType);

protected:
	friend class FStateTreeEditorModule;

	static UE_API void Register();
	static UE_API void Unregister();

private:
	UE_API FStateTreeEditorStyle();
};

#undef UE_API
