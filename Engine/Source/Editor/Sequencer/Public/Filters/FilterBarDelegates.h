// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "MVVM/ViewModelPtr.h"

namespace UE::Sequencer
{
class IOutlinerExtension;

DECLARE_MULTICAST_DELEGATE_TwoParams(FChangeOutlinerExtensionFilterState, const TViewModelPtr<IOutlinerExtension>&, bool bIsFilteredOut);
}