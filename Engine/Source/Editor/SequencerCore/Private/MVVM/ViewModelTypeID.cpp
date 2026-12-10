// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/ViewModelTypeID.h"

namespace UE
{
namespace Sequencer
{

uint32 FViewModelTypeID::RegisterNewID()
{
	static uint32 ID = 0;
	return ID++;
}

} // namespace Sequencer
} // namespace UE

