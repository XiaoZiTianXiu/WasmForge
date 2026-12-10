// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"
#include "ToolMenuEntry.h"

class SStaticMeshEditorViewport;
class SWidget;

namespace UE::StaticMeshEditor
{
FToolMenuEntry CreateLODSubmenu();
FToolMenuEntry CreateShowSubmenu();
FToolMenuEntry CreateAspectRatioSubmenu();

TSharedRef<SWidget> GenerateLODMenuWidget(const TSharedPtr<SStaticMeshEditorViewport>& InStaticMeshEditorViewport);
TSharedRef<SWidget> GenerateShowMenuWidget(const TSharedPtr<SStaticMeshEditorViewport>& InStaticMeshEditorViewport);

void FillShowSubmenu(UToolMenu *InMenu);
void FillAspectRatioSubmenu(UToolMenu* InMenu);

FText GetLODMenuLabel(const TSharedPtr<SStaticMeshEditorViewport>& InStaticMeshEditorViewport);

void ExtendViewModesSubmenu(FName InViewModesSubmenuName);
}
