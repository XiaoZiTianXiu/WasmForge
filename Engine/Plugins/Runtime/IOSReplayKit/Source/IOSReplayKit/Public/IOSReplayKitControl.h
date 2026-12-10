// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "IOSReplayKitControl.generated.h"

UCLASS()
class IOSREPLAYKIT_API UIOSReplayKitControl : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
	
public:
	UFUNCTION( BlueprintCallable, Category="IOSReplayKit", meta = (WorldContext = "WorldContextObject", Keywords = "replaykit record"))
	static void StartRecording(bool bMicrophoneEnabled = true);

	UFUNCTION( BlueprintCallable, Category="IOSReplayKit", meta = (WorldContext = "WorldContextObject", Keywords = "replaykit record"))
	static void StopRecording();
    
    UFUNCTION( BlueprintCallable, Category="IOSReplayKit", meta = (WorldContext = "WorldContextObject", Keywords = "replaykit capture"))
    static void StartCaptureToFile(bool bMicrophoneEnabled = true);
    
    UFUNCTION( BlueprintCallable, Category="IOSReplayKit", meta = (WorldContext = "WorldContextObject", Keywords = "replaykit capture"))
    static void StopCapture();
};
