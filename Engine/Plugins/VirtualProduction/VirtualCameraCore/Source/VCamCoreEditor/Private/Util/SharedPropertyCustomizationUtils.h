// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class IDetailPropertyRow;
class IPropertyHandle;
class UVCamStateSwitcherWidget;
struct FSlateFontInfo;

namespace UE::VCamCoreEditor::StateSwitcher
{
	/** Shared logic for customizing UVCamStateSwitcherWidget::CurrentState to display a drop-down widget. */
	void CustomizeCurrentState(UVCamStateSwitcherWidget& StateSwitcher, IDetailPropertyRow& DetailPropertyRow, TSharedRef<IPropertyHandle> CurrentStatePropertyHandle, const FSlateFontInfo& RegularFont);
}
