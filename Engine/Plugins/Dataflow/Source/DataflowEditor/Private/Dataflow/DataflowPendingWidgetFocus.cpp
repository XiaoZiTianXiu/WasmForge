// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowPendingWidgetFocus.h"

#include "Dataflow/DataflowEditorOptions.h"
#include "UObject/UnrealType.h"

FDataflowPendingWidgetFocus::FDataflowPendingWidgetFocus()
	: PendingFocus(FPendingWidgetFocus::MakeNoTextEdit())
{
	if (UDataflowEditorOptions* Options = GetMutableDefault<UDataflowEditorOptions>())
	{
		EditorOptionsChangedHandle = Options->OnSettingChanged().AddRaw(this, &FDataflowPendingWidgetFocus::OnEditorOptionsChanged);
		PendingFocus.Enable(Options->bPendingFocusOnHover);
	}
}

FDataflowPendingWidgetFocus::~FDataflowPendingWidgetFocus()
{
	if (EditorOptionsChangedHandle.IsValid())
	{
		if (UDataflowEditorOptions* Options = GetMutableDefault<UDataflowEditorOptions>())
		{
			Options->OnSettingChanged().Remove(EditorOptionsChangedHandle);	
		}
		EditorOptionsChangedHandle.Reset();
	}
}

void FDataflowPendingWidgetFocus::SetPendingFocusIfNeeded(const TWeakPtr<SWidget>& InWidget)
{
	PendingFocus.SetPendingFocusIfNeeded(InWidget);
}

void FDataflowPendingWidgetFocus::ResetPendingFocus()
{
	PendingFocus.ResetPendingFocus();
}

void FDataflowPendingWidgetFocus::OnEditorOptionsChanged(UObject* /*InObject*/, FPropertyChangedEvent& InPropertyChangedEvent)
{
	if (InPropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UDataflowEditorOptions, bPendingFocusOnHover))
	{
		const UDataflowEditorOptions* Options = GetDefault<UDataflowEditorOptions>();
		PendingFocus.Enable(Options ? Options->bPendingFocusOnHover : false);
	}
}
