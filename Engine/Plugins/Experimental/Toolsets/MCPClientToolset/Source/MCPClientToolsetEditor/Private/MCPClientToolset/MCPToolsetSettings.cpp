// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MCPClientToolset/MCPToolsetSettings.h"

#if WITH_EDITOR
#include "Editor.h"
#include "MCPClientToolset/MCPClientToolsetSubsystem.h"
#include "UObject/UnrealType.h"
#endif

UMCPToolsetSettings::UMCPToolsetSettings()
{
	CategoryName = TEXT("AgenticWorkflows");
	SectionName  = TEXT("MCP Toolset Servers");
}

#if WITH_EDITOR
void UMCPToolsetSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Ignore interactive edits (mid-drag spinbox, in-progress text). Each tears down and reconnects
	// every changed server, so acting on them drives a reconnect storm against partial values; wait
	// for the committed change instead.
	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive)
	{
		return;
	}

	// Refresh whenever the MCPServers array changes, from either the Preferences UI or a programmatic
	// settings write. Gate on the member name so unrelated property edits are ignored.
	const FName MemberName = PropertyChangedEvent.MemberProperty ? PropertyChangedEvent.MemberProperty->GetFName() : PropertyChangedEvent.GetPropertyName();
	if (MemberName != GET_MEMBER_NAME_CHECKED(UMCPToolsetSettings, MCPServers))
	{
		return;
	}

	if (!GEditor)
	{
		return;
	}

	UMCPClientToolsetSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMCPClientToolsetSubsystem>();
	if (!Subsystem)
	{
		return;
	}

	Subsystem->RefreshFromSettings();
}
#endif
