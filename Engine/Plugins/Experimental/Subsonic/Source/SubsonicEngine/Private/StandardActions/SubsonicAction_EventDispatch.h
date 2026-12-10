// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "GameplayTagContainer.h"
#include "SubsonicEventCollection.h"

#include "SubsonicAction_EventDispatch.generated.h"


namespace UE::Subsonic
{
	namespace Core
	{
		// Forward Declarations
		struct FSubsonicExecutor;
	} // namespace Core

	UENUM()
	enum class EEventResolutionRule : uint8
	{
		First,
		Last,
		Random,
		Index
	};

	USTRUCT(MinimalAPI, DisplayName = "Delay Event")
	struct FSubsonicEventAction_DelayEvent : public Core::FSubsonicEventActionBase
	{
		GENERATED_BODY()

	public:
		virtual ~FSubsonicEventAction_DelayEvent() = default;

		virtual void Execute(const Core::FSubsonicExecutor& InExecutor, const Core::FActionHandle& InHandle, const Core::FExecutorContext& InContext) const override;

#if WITH_EDITOR
		virtual FText GetDisplayInfo() const override;
		virtual void InitializeDefaultName(const UScriptStruct* ActionStruct, FName BaseName) override;
#endif // WITH_EDITOR

		// Identifier used to cancel or replace delay in progress.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action", meta = (NoBinding))
		FName DelayName;

		// Event to execute after the given delay.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
		FGameplayTag EventName;

		// Delay amount in seconds. If 0.0f or negative, event is executed immediately.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action", meta = (DisplayName = "Delay (sec)"))
		float Delay = 1.0f;
	};

	USTRUCT(MinimalAPI, DisplayName = "Cancel Delay Event")
	struct FSubsonicEventAction_DelayEvent_Cancel : public Core::FSubsonicEventActionBase
	{
		GENERATED_BODY()

	public:
		virtual ~FSubsonicEventAction_DelayEvent_Cancel() = default;

		virtual void Execute(const Core::FSubsonicExecutor& InExecutor, const Core::FActionHandle& InHandle, const Core::FExecutorContext& InContext) const override;

#if WITH_EDITOR
		virtual FText GetDisplayInfo() const override;
		virtual void InitializeDefaultName(const UScriptStruct* ActionStruct, FName BaseName) override;
#endif // WITH_EDITOR

		// Identifier of the delay to cancel. Must match the DelayName on the corresponding Delay Event action.
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action", meta = (NoBinding))
		FName DelayName = "Delay01";
	};
} // namespace UE::Subsonic