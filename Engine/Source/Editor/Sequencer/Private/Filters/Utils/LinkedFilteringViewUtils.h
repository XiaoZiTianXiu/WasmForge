// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

namespace UE::Sequencer
{
class ILinkedFilterViewModel;

/** Utility for binding ToggleLinkedFiltering to FExecuteAction. */
void ToggleLinkedFiltering(TWeakPtr<ILinkedFilterViewModel> InWeakViewModel);
/** Utility for binding ToggleLinkedFiltering to FIsActionChecked. */
bool IsLinkedFilteringActionChecked(TWeakPtr<ILinkedFilterViewModel> InWeakViewModel);
}
