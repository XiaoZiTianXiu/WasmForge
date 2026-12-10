// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/Extensions/IRecyclableExtension.h"
#include "MVVM/ViewModelPtr.h"

namespace UE
{
namespace Sequencer
{

void IRecyclableExtension::CallOnRecycle(const TViewModelPtr<IRecyclableExtension>& RecyclableItem)
{
	if (RecyclableItem)
	{
		RecyclableItem->OnRecycle();
	}
}

} // namespace Sequencer
} // namespace UE

