// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "Types/ISlateMetaData.h"
#include "WFTags.h"
#include "Widgets/SToolTip.h"

namespace UE::WidgetFinder::Private::Widgets
{
	/**
	 * Creates a tooltip the store ignores. Tooltip open in a window of their own, outside the panel's tagged subtree,
	 * so an untagged one mirrors itself into the store every time it shows... Every panel tooltip goes through here.
	 */
	inline TSharedRef<SToolTip> MakeIgnoredToolTip(TAttribute<FText> Text)
	{
		const TSharedRef<SToolTip> ToolTip = SNew(SToolTip).Text(MoveTemp(Text));
		ToolTip->AddMetadata(MakeShared<FTagMetaData>(IgnoreWidgetTreeTag));
		return ToolTip;
	}
}
