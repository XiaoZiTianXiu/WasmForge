// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateIMInGameWindow.h"

#include "SlateIM.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SlateIMInGameWindow)

void ASlateIMInGameWindow::Init(const FName& InWindowName, const FStringView& InWindowTitle)
{
	WindowName = InWindowName;
	WindowTitle = InWindowTitle;
}

void ASlateIMInGameWindow::DrawWidget(const float DeltaTime)
{
	const bool bIsDrawingWindow = SlateIM::BeginWindowRoot(
		WindowName,
		{
			.WindowTitle = WindowTitle,
			.WindowSize = WindowSize
		}
	);

	if (bIsDrawingWindow)
	{
		DrawContent(DeltaTime);
	}
	SlateIM::EndRoot();

	if (!bIsDrawingWindow && !bDestroyRequested)
	{
		bDestroyRequested = true;
		Server_Destroy();
	}
}
