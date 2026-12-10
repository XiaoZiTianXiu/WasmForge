// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modification/CurveEditorCommandChange.h"

#include "Containers/UnrealString.h"
#include "CurveEditorTransactionObject.h"

namespace UE::CurveEditor
{
bool FCurveEditorCommandChange::HasExpired(UObject* InObject) const
{
	return !GetCurveEditor().IsValid();
}

FString FCurveEditorCommandChange::ToString() const
{
	return TEXT("FCurveEditorCommandChange");
}

TSharedPtr<FCurveEditor> FCurveEditorCommandChange::GetCurveEditor() const
{
	return WeakCurveEditor.Pin();
}
}
