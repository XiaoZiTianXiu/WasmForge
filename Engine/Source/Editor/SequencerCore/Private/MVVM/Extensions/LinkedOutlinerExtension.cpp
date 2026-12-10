// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/Extensions/LinkedOutlinerExtension.h"

#include "MVVM/Extensions/IOutlinerExtension.h"

namespace UE
{
namespace Sequencer
{

FLinkedOutlinerExtension::FLinkedOutlinerExtension()
{
}

TViewModelPtr<IOutlinerExtension> FLinkedOutlinerExtension::GetLinkedOutlinerItem() const
{
	return WeakModel.Pin();
}

void FLinkedOutlinerExtension::SetLinkedOutlinerItem(const TViewModelPtr<IOutlinerExtension>& InOutlinerItem)
{
	WeakModel = InOutlinerItem;
}

} // namespace Sequencer
} // namespace UE

