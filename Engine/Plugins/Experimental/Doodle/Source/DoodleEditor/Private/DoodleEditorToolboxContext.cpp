// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorToolboxContext.h"
#include "Containers/UnrealString.h"
#include "DoodleEditorToolbox.h"
#include "Framework/Commands/UICommandList.h"
#include "Modes/DoodleEditorContext.h"
#include "Widgets/SDoodleEditorOverlay.h"

namespace UE::Doodle
{

void UDoodleEditorToolboxContext::Initialize(TSharedRef<const FEditorToolbox> InToolbox, TSharedRef<FUICommandList> InCommandList)
{
	ToolboxWeak = InToolbox;

	CommandList = MakeShared<FUICommandList>();
	InCommandList->Append(CommandList.ToSharedRef());
}

TSharedPtr<const FEditorToolbox> UDoodleEditorToolboxContext::GetToolbox() const
{
	return ToolboxWeak.Pin();
}

UObject* UDoodleEditorToolboxContext::FindOverlayContext(UClass* InContextClass) const
{
	if (TSharedPtr<SEditorOverlay> EditorOverlay = GetEditorOverlay())
	{
		return EditorOverlay->FindContextObject(InContextClass);	
	}
	return nullptr;
}

FString UDoodleEditorToolboxContext::GetOverlayContextDescription() const
{
	if (TSharedPtr<SEditorOverlay> EditorOverlay = GetEditorOverlay())
	{
		return EditorOverlay->GetOverlayContext()->GetDescription();
	}
	return FString();
}

TSharedPtr<FUICommandList> UDoodleEditorToolboxContext::GetCommandList() const
{
	return CommandList;
}

TSharedPtr<FMode> UDoodleEditorToolboxContext::GetActiveMode() const
{
	if (TSharedPtr<SEditorOverlay> EditorOverlay = GetEditorOverlay())
	{
		return EditorOverlay->GetActiveMode();
	}
	return nullptr;
}

TSharedPtr<SEditorOverlay> UDoodleEditorToolboxContext::GetEditorOverlay() const
{
	if (TSharedPtr<const FEditorToolbox> Toolbox = GetToolbox())
	{
		return Toolbox->GetEditorOverlay();
	}
	return nullptr;
}

} // UE::Doodle
