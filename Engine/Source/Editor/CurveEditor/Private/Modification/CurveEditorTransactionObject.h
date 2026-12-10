// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "Templates/SharedPointer.h"
#include "CurveEditorTransactionObject.generated.h"

class FCurveEditor;

/**
 * The object type that the transaction system associates FCommandChanges for the FCurveEditor with.
 *
 * By design, the transaction system requires a UObject to associate FCommandChanges with. This is usually an asset.
 * Conceptually, instances of this class will act as an "asset" and the associated FCurveEditor contains the "asset data", i.e. its  FCurveModels.
 */
UCLASS(MinimalAPI)
class UCurveEditorTransactionObject : public UObject
{
	GENERATED_BODY()
public:

	/** The curve editor this object is associated with. Used by commands to retrieve the */
	TWeakPtr<FCurveEditor> OwningCurveEditor;
};
