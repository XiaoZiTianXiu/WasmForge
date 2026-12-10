// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/Optional.h"
#include "Templates/UniquePtr.h"

class FCurveEditor;
class FScopedTransaction;
class ICurveEditorKeyDragOperation;
enum class ECurvePointType : uint8;
struct FCurvePointHandle;

namespace UE::CurveEditor
{
/** Creates the drag operation based on InKeyType. */
TUniquePtr<ICurveEditorKeyDragOperation> CreateAndInitializeKeyDrag(
	FCurveEditor& InCurveEditor, ECurvePointType InKeyType, const TOptional<FCurvePointHandle>& InCardinalPoint
	);

/** Creates the transaction that the ICurveEditorKeyDragOperation created by CreateKeyDrag would use. */
TUniquePtr<FScopedTransaction> CreateKeyOperationTransaction(ECurvePointType InKeyType, const int32 InNumKeys);
/** Version that determines the number of selected keys. */
TUniquePtr<FScopedTransaction> CreateKeyOperationTransaction(const FCurveEditor& InCurveEditor, ECurvePointType InKeyType);
}
