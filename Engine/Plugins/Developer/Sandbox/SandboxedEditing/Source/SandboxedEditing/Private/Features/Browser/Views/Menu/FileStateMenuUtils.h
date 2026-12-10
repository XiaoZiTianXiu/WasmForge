// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Templates/SharedPointerFwd.h"

class FMenuBuilder;
class FUICommandList;
namespace UE::SandboxedEditing { class SFileStateListView; }
template<typename ObjectType> class TAttribute;

namespace UE::SandboxedEditing::FileStateMenu
{
/** @return Gets the non-sandbox file paths selected in InListView. */
TArray<FString> TransformSelectedItems(const TSharedRef<SFileStateListView>& InListView);
/** @return Attribute returning result of TransformSelectedItems. */
TAttribute<TArray<FString>> MakeSelectedFilesAttribute(const TSharedRef<SFileStateListView>& InListView);

/** Appends entries that are shared across all menus. */
void AppendMenu(FMenuBuilder& InMenuBuilder);
}
