// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AudioAnalyzer.h"
#include "Containers/Ticker.h"
#include "Subsystems/EngineSubsystem.h"
#include "AudioAnalyzerSubsystem.generated.h"

class UWorld;

/** 
* Class manages querying analysis results from various audio analyzers.
*/
UCLASS(MinimalAPI)
class UAudioAnalyzerSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	AUDIOANALYZER_API UAudioAnalyzerSubsystem();
	AUDIOANALYZER_API ~UAudioAnalyzerSubsystem();

	AUDIOANALYZER_API bool Tick(float DeltaTime);

	//~ Begin USubsystem
	AUDIOANALYZER_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	AUDIOANALYZER_API virtual void Deinitialize() override;
	//~ End USubsystem

	AUDIOANALYZER_API void RegisterAudioAnalyzer(UAudioAnalyzer* InAnalyzer);
	AUDIOANALYZER_API void UnregisterAudioAnalyzer(UAudioAnalyzer* InAnalyzer);

	static AUDIOANALYZER_API UAudioAnalyzerSubsystem* Get();

private:

	UPROPERTY(Transient);
	TArray<TObjectPtr<UAudioAnalyzer>> AudioAnalyzers;

	FTSTicker::FDelegateHandle TickerHandle;
};
