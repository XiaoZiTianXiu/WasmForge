// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextModuleItemDetails.h"

#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "FAnimNextModuleItemDetails"

namespace UE::UAF::Editor
{

const FSlateBrush* FAnimNextModuleItemDetails::GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const
{
	return FAppStyle::GetBrush(TEXT("GraphEditor.Function_24x"));
}

} // UE::UAF::Editor

#undef LOCTEXT_NAMESPACE // "FAnimNextFunctionItemDetails"
