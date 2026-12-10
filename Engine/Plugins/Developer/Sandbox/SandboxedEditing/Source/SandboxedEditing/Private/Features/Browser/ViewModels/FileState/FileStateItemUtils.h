// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Templates/SharedPointerFwd.h"

namespace UE::FileSandboxCore { struct FGatheredFileChanges; }

namespace UE::SandboxedEditing
{
struct FFileStateItem;

/** @return An item array transformed from FGatheredFileChanges  */
TArray<TSharedPtr<FFileStateItem>> MakeItemsFromFileChanges(const FileSandboxCore::FGatheredFileChanges& InChanges);
}

