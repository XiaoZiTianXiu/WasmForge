// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Misc/Change.h"

class UObject;

namespace UE::ControlRig
{
/** Base class for command changes in control rig. */
class FControlRigCommandChange : public FCommandChange
{
public:
	
	virtual FString ToString() const override { return TEXT("ControlRigCommand"); }

	/** Adds the command to the undo buffer. */
	static void StoreUndo(UObject* Object, TUniquePtr<FControlRigCommandChange> Change, const FText& Description = FText::GetEmpty());
};
}
