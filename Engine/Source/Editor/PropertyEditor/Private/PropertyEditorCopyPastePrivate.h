// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "PropertyHandle.h"
#include "PropertyNode.h"

/** Utilities related to copy/paste. */
namespace UE::PropertyEditor::Private
{
	/** Get property path from handle, or node if the handle isn't valid. */
	[[nodiscard]] PROPERTYEDITOR_API FString GetPropertyPath(
		TUniqueFunction<const TSharedPtr<IPropertyHandle>()>&& GetPropertyHandle,
		TUniqueFunction<const TSharedPtr<FPropertyNode>()>&& GetPropertyNode);
}
