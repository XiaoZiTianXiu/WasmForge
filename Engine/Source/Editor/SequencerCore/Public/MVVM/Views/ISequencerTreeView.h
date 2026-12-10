// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Views/STreeView.h"
#include "MVVM/ViewModels/ViewModel.h"

namespace UE
{
namespace Sequencer
{

class ISequencerTreeView : public STreeView<TWeakPtr<FViewModel>>
{
};

} // namespace Sequencer
} // namespace UE
