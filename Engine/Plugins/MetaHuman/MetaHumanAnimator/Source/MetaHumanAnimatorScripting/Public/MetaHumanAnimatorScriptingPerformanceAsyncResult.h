// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Pipeline/PipelineData.h"
#include "CaptureCancellableAsyncResult.h"
#include "Containers/Ticker.h"

#include "MetaHumanAnimatorScriptingPerformanceTypes.h"

#include "MetaHumanAnimatorScriptingPerformanceAsyncResult.generated.h"

class UFootageCaptureData;
class UMetaHumanPerformance;
class FMetaHumanPerformanceNotifier;

/**
 * Async result envelope for generation and processing. The framework resolves the complete Value, or a terminal classified error,
 * including a pipeline that failed or was canceled, in the same model call. GetProgress() reports the processing and
 * Cancel() stops it.
 */
//~ Retains target/config UObject references and owns stage-event subscription lifetime. Subscribe before StartPipeline; tear down on success and on failure.
//~ Uses Cancel(), GetProgress() and the progress state of UCaptureCancellableAsyncResult, but never Start()/Finish(): that tracking makes engine exit wait on the game thread for the call to finish, and processing finishes on the game thread, so the wait would deadlock. The result is rooted for its lifetime instead.
UCLASS(BlueprintType, MinimalAPI)
class UMetaHumanPerformanceProcessingAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:
	/** Complete generation result. Terminal failures are represented by the inherited error channel. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Result")
	FMetaHumanPerformanceGenerationResult Value;

	/** Internal retained target footage for the operation lifetime. */
	UPROPERTY()
	TObjectPtr<UFootageCaptureData> Footage;

	/** Internal retained Performance asset for the operation lifetime. */
	UPROPERTY()
	TObjectPtr<UMetaHumanPerformance> Performance;

	void Complete(FMetaHumanPerformanceGenerationResult InValue);

	/**
	 * Terminally fail the call with a classified error, composing the [Label] prefix from InErrorCode.
	 *
	 * The label is derived from the enumerator name rather than written out by the caller, so the documented
	 * error contract and the text the model actually receives cannot drift apart.
	 *
	 * InNextAction is folded into the composed message rather than stored on Value: the tool call transport
	 * discards Value entirely once the base Error string is set (UAsyncFunctionResult::GetValueAsJson returns
	 * null while Error is non-empty), so anything written to Value here would never reach the caller.
	 *
	 * @param InErrorCode  Classified cause; supplies the bracket label.
	 * @param InDetail     What went wrong, in one sentence.
	 * @param InNextAction The concrete correction the caller should make.
	 * @param InFieldName  Offending parameter name for InvalidParams, producing [InvalidParams:FieldName]. Empty for every other code.
	 */
	void Fail(EMetaHumanPerformanceErrorCode InErrorCode, const FString& InDetail, const FString& InNextAction, const FString& InFieldName = FString());
	void AttachPerformance(UMetaHumanPerformance* InPerformance);
	void AttachNotifier(TSharedRef<FMetaHumanPerformanceNotifier> InNotifier);
	void ResetNotifier();
	/** Shows the progress notification, and starts reporting progress and acting on Cancel(). Call once the pipeline has started. */
	void StartNotifier();
	void HandleStageFinished(int32 InStage);
	void HandleProcessingFinished(TSharedPtr<const UE::MetaHuman::Pipeline::FPipelineData> InPipelineData);
	void SetStartTimeSeconds(double InStartTimeSeconds);
	void SetStageStartTimeSeconds(double InStageStartTimeSeconds);

private:

	void CancelPerformance();
	void HandleFrameProcessed(int32 InFrame);
	/** Polls for Cancel(), which only sets a flag. */
	bool TickCancel(float InDeltaTime);
	void StopTracking();

	FTSTicker::FDelegateHandle CancelTickerHandle;
	bool bCancelRequested = false;

	TSharedPtr<FMetaHumanPerformanceNotifier> Notifier;
	bool bFinished = false;
	double StartTimeSeconds = 0.0;
	double StageStartTimeSeconds = 0.0;
};
