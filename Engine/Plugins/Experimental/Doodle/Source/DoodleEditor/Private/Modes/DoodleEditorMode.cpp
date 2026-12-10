// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modes/DoodleEditorMode.h"
#include "Framework/Commands/UICommandList.h"
#include "Widgets/SNullWidget.h"

namespace UE::Doodle
{

FMode::FMode()
	: CommandList(MakeShared<FUICommandList>())
{
}

void FMode::Initialize(FName InModeName, TSharedRef<IEditorContext> InContext)
{
	ModeName = InModeName;
	OnInitialize(InContext);
}

FName FMode::GetModeName() const
{
	return ModeName;
}

TSharedRef<FUICommandList> FMode::GetCommandList() const
{
	return CommandList;
}

void FMode::Enter()
{
	OnEnter();
}

void FMode::Exit()
{
	OnExit();
}

TSharedRef<SWidget> FMode::GetWidget() const
{
	if (TSharedPtr<SWidget> Widget = OnGetWidget())
	{
		return Widget.ToSharedRef();
	}
	return SNullWidget::NullWidget;
}

void FMode::PopulateToolbox(UToolMenu* InToolMenu) const
{
	if (InToolMenu)
	{
		OnPopulateToolbox(InToolMenu);
	}
}

TSharedPtr<SWidget> FMode::GetToolboxHeader() const
{
	return OnGetToolboxHeader();
}

FReply FMode::GetDefaultReply() const
{
	return OnGetDefaultReply().Get(FReply::Unhandled());
}

void FMode::BeginCapture()
{
	OnBeginCapture();
}

void FMode::EndCapture()
{
	OnEndCapture();
}

} // UE::Doodle
