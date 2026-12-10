// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorClipboardShareTarget.h"
#include "DoodleEditorSettings.h"
#include "ImageCore.h"
#include "Misc/DoodleEditorCaptureFunctions.h"
#include "Share/Clipboard/DoodleClipboard.h"
#include "Share/DoodleEditorShareRequest.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "DoodleEditorClipboardShareTarget"

namespace UE::Doodle
{

FShareTargetMetadata FShareTargetClipboard::GetMetadata() const
{
	return
		{
			.Name        = "Copy",
			.DisplayName = LOCTEXT("CopyDisplayName", "Copy"),
			.ToolTip     = LOCTEXT("CopyTooltip", "Copies the drawing to the clipboard"),
			.Icon        = FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Copy"),
			.Category    = EShareTargetCategory::General,
		};
}

bool FShareTargetClipboard::IsCompatible(const FShareRequest& InRequest) const
{
	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();
	return FDoodleClipboard::SupportsImages()
		&& Settings && CanCaptureScene(InRequest.GetContext(), Settings->GetCaptureSceneOptions());
}

bool FShareTargetClipboard::Share(const FShareRequest& InRequest)
{
	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();
	if (!Settings)
	{
		return false;
	}

	return UE::Doodle::CaptureScene(InRequest.GetContext(),
		[](FImageView InImageView)->bool
		{
			return FDoodleClipboard::CopyImage(InImageView);
		}, Settings->GetCaptureSceneOptions());
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
