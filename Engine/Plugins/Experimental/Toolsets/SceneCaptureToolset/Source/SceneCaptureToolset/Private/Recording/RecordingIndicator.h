// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"

class SButton;
class STextBlock;
class SWidget;
class SWindow;
struct FSceneCaptureRecordingStatus;

namespace UE::SceneCaptureToolset::Recording
{
	class IRecordingFrameSource;

	/**
	 * What tells the human a viewport is being recorded, and lets them end it: a red border on the inside edge of
	 * the viewport, which is captured, plus the Stop and Cancel controls. In the editor the controls are a floating
	 * window that the recording cannot capture and that cannot be closed; in Game builds they sit in the viewport's
	 * top-right corner and are captured. Exists exactly as long as the recording it belongs to. Game thread only.
	 */
	class FRecordingIndicator
	{
	public:
		/** Source must outlive this indicator. */
		explicit FRecordingIndicator(IRecordingFrameSource& Source);
		~FRecordingIndicator();

		FRecordingIndicator(const FRecordingIndicator&) = delete;
		FRecordingIndicator& operator=(const FRecordingIndicator&) = delete;

		/** Shows Status's elapsed time, or FinalizeFraction (0 to 1) of the file written once capture has stopped. */
		void Update(const FSceneCaptureRecordingStatus& Status, float FinalizeFraction);

	private:
		TSharedRef<SWidget> MakeControls();
		FVector2D GetInitialWindowPosition() const;

		IRecordingFrameSource& Source;
		TSharedPtr<SWidget> Border;
		/** The Game build's controls, attached over the viewport. Null in the editor, which uses Window. */
		TSharedPtr<SWidget> OverlayControls;
		TSharedPtr<SWindow> Window;
		TSharedPtr<STextBlock> StateText;
		TSharedPtr<SButton> StopButton;
		FString ShownText;
	};
}
