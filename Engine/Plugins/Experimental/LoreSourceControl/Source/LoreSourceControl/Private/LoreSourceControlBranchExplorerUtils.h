// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlSchema.h"

namespace LoreSourceControlBranchExplorerUtils
{

/** The revision as shown by the branch explorer, credited to the user who brought it into its branch */
TSharedPtr<FLoreBranchExplorerRevisionData> MakeRevisionData(const FLoreSourceControlSnapshot& InSnapshot);
/** Same, read back from the text the details operation of the provider lists */
TSharedPtr<FLoreBranchExplorerRevisionData> MakeRevisionData(const TMap<FString, FString>& InDetails);

} // namespace LoreSourceControlBranchExplorerUtils
