// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SDropTarget.h"
#include "Styling/SlateColor.h"

/** This allows setting of the private variable InvalidColor in the SDropTarget class. */
namespace UE::DynamicMaterialEditor::Private
{
	namespace DropTarget
	{
		template <auto SDropTarget::* Member>
		struct FDropTargetSetter
		{
			friend void SetInvalidColor(SDropTarget* InDropTarget, const FSlateColor& InNewColor)
			{
				InDropTarget->*Member = InNewColor;
			}
		};

		template struct FDropTargetSetter<&SDropTarget::InvalidColor>;
		void SetInvalidColor(SDropTarget* InDropTarget, const FSlateColor& InNewColor);
	}
}
