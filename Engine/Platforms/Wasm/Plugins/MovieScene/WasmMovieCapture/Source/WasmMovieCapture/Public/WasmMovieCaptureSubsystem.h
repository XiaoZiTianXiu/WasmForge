// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include <atomic>
#include "WasmMovieCaptureSubsystem.generated.h"

class ALevelSequenceActor;
class ULevelSequence;
class ULevelSequencePlayer;

UENUM(BlueprintType)
enum class EWasmMovieCaptureContainer : uint8
{
	MP4 UMETA(DisplayName = "MP4 (Fragmented ISO BMFF)"),
	WebM UMETA(DisplayName = "WebM (EBML/Matroska)")
};

USTRUCT(BlueprintType)
struct FWasmMovieCaptureSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	int32 Width = 1920;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	int32 Height = 1080;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	int32 Fps = 30;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	float BitrateMbps = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	EWasmMovieCaptureContainer Container = EWasmMovieCaptureContainer::MP4;

	/** WebCodecs codec string (e.g. "avc1.640028" for H.264 MP4, "vp09.00.10.08" for VP9 WebM). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	FString Codec = TEXT("avc1.640028");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	int32 KeyframeIntervalFrames = 60;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	bool bCaptureAudio = true;

	/** Use browser showSaveFilePicker for streaming disk writes when user-activated; falls back to Blob download. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	bool bUseSaveFilePicker = true;

	/** Optional automatic stop duration in seconds (0 = manual StopCapture or end of LevelSequence). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	float DurationSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	FString SuggestedFileName = TEXT("Capture");

	/** Optional LevelSequence to spawn and play deterministically during capture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wasm Movie Capture")
	TObjectPtr<ULevelSequence> LevelSequence = nullptr;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWasmMovieCaptureCompleted, int64, TotalFrames, const FString&, OutputFileName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWasmMovieCaptureError, const FString&, ErrorMessage);

/**
 * Offline fixed-timestep WebGPU + WebCodecs video/audio capture subsystem for Wasm.
 */
UCLASS()
class WASMMOVIECAPTURE_API UWasmMovieCaptureSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Wasm Movie Capture")
	static bool IsSupported();

	UFUNCTION(BlueprintCallable, Category = "Wasm Movie Capture")
	bool StartCapture(const FWasmMovieCaptureSettings& Settings);

	UFUNCTION(BlueprintCallable, Category = "Wasm Movie Capture")
	void StopCapture();

	UFUNCTION(BlueprintPure, Category = "Wasm Movie Capture")
	bool IsCapturing() const { return bCapturing; }

	UFUNCTION(BlueprintPure, Category = "Wasm Movie Capture")
	int64 GetCapturedFrameCount() const { return SharedCapturedFrameCount ? SharedCapturedFrameCount->load(std::memory_order_relaxed) : 0; }

	UPROPERTY(BlueprintAssignable, Category = "Wasm Movie Capture")
	FOnWasmMovieCaptureCompleted OnCaptureCompleted;

	UPROPERTY(BlueprintAssignable, Category = "Wasm Movie Capture")
	FOnWasmMovieCaptureError OnCaptureError;

private:
	class FSubmixTapListener;

	UFUNCTION()
	void HandleSequenceFinished();

	bool HandleGameThreadTick(float DeltaTime);

	void ApplyOfflineTimestep(int32 TargetFps);
	void RestoreTimestep();
	void CleanupResources(bool bAbortSession);

	bool bCapturing = false;
	bool bFinalizing = false;
	int32 ActiveSessionId = 0;
	int32 ActiveFps = 30;
	int64 TargetFrameLimit = 0;

	TSharedPtr<std::atomic<bool>, ESPMode::ThreadSafe> SharedCaptureActive;
	TSharedPtr<std::atomic<int64>, ESPMode::ThreadSafe> SharedCapturedFrameCount;
	TSharedPtr<std::atomic<int64>, ESPMode::ThreadSafe> SharedNextFrameIndex;

	bool bSavedFixedTimeStep = false;
	double SavedFixedDeltaTime = 1.0 / 30.0;

	TSharedPtr<FSubmixTapListener, ESPMode::ThreadSafe> SubmixListener;
	TWeakObjectPtr<ULevelSequencePlayer> ActiveSequencePlayer;
	TWeakObjectPtr<ALevelSequenceActor> ActiveSequenceActor;

	FTSTicker::FDelegateHandle TickerHandle;
};
