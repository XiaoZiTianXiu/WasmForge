// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleEditorToolboxContext.h"
#include "Modes/DoodleEditorMode.h"
#include "UObject/ObjectPtr.h"

namespace UE::Doodle
{

/** Holds information on the doodle drawing being shared through its context */
struct FShareRequest
{
	explicit FShareRequest(const UDoodleEditorToolboxContext* InContext);

	const UDoodleEditorToolboxContext* GetContext() const
	{
		return Context;
	}

	/** Returns the active mode if it is of the given type */
	template<typename T> requires CMode<T>
	TSharedPtr<T> CastActiveMode() const
	{
		if (Context)
		{
			return Context->CastActiveMode<T>();
		}
		return nullptr;
	}

private:
	TObjectPtr<const UDoodleEditorToolboxContext> Context;
};

} // UE::Doodle
