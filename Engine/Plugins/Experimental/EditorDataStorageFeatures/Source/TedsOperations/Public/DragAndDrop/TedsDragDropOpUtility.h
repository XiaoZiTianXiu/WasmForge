// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#define UE_API TEDSOPERATIONS_API

class FDragDropOperation;
namespace UE::Editor::DataStorage
{
class FRowHandleArray;
}

namespace UE::Editor::DataStorage::DragAndDrop
{

/** Tries to convert the dropped data into rows. Returns true if all data was successfully converted. */
UE_API bool GetRowsFromData(FRowHandleArray& OutRows, const FDragDropOperation& InData);

}

#undef UE_API
