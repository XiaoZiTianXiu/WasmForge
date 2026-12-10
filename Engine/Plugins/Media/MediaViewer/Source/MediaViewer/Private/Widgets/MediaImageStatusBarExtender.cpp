// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/MediaImageStatusBarExtender.h"

namespace UE::MediaViewer
{

void FMediaImageStatusBarExtender::AddExtension(FName InExtensionHook, EExtensionHook::Position InHookPosition,
	const TSharedPtr<FUICommandList>& InCommands, const FMediaImageStatusBarExtension::FDelegate& InDelegate)
{
	FMediaImageStatusBarExtension& Extension = Extensions.AddDefaulted_GetRef();
	Extension.Hook = InExtensionHook;
	Extension.HookPosition = InHookPosition;
	Extension.CommandList = InCommands;
	Extension.Delegate = InDelegate;
}

void FMediaImageStatusBarExtender::Apply(FName InExtensionHook, EExtensionHook::Position InHookPosition,
	const TSharedRef<SHorizontalBox>& InHorizontalBox) const
{
	for (const FMediaImageStatusBarExtension& Extension : Extensions)
	{
		if (Extension.Hook == InExtensionHook && Extension.HookPosition == InHookPosition)
		{
			Extension.Delegate.ExecuteIfBound(InHorizontalBox);
		}
	}
}

} // UE::MediaViewer
