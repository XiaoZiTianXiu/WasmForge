// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExecuteContext.h"
#include "Graph/RigUnit_AnimNextBase.h"
#include "Notify/UAFNotifyPayload.h"
#include "RigUnit_HandleNotifyEvents.generated.h"

#define UE_API UAF_API

/** Base for the four notify events. Provides notify payload. */
USTRUCT(meta=(Abstract, Category="Notify Handler", NodeColor="1, 0, 0"))
struct FRigUnit_AnimNextNotifyEventBase : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	FRigUnit_AnimNextNotifyEventBase() = default;

	virtual FString GetUnitLabel() const override { return GetEventName().ToString(); }
	virtual bool CanOnlyExistOnce() const override { return true; }

	/** Execution flow output - wire into downstream handler logic. */
	UPROPERTY(EditAnywhere, DisplayName="Execute", Category="Events", meta=(Output))
	FAnimNextExecuteContext ExecuteContext;

	/** The notify dispatch payload for this fire - wire fields downstream. */
	UPROPERTY(EditAnywhere, Category="Notify", meta=(Output))
	FUAFNotifyPayload Payload;
};


/** Notify Point Handler. Invoked once per point-notify dispatch. */
USTRUCT(meta=(DisplayName="Handle Notify", Category="Notify Handler", Keywords="Notify,Handler"))
struct FRigUnit_HandleNotify : public FRigUnit_AnimNextNotifyEventBase
{
	GENERATED_BODY()

	static inline const FLazyName EventName = FLazyName("HandleNotify");

	RIGVM_METHOD()
	UE_API virtual void Execute() override;
	virtual FName GetEventName() const override final { return EventName; }
};


/** Notify Span Handler. Invoked when a span begins. */
USTRUCT(meta=(DisplayName="Handle Notify Begin", Category="Notify Handler", Keywords="Notify,Handler,Begin"))
struct FRigUnit_HandleNotifyBegin : public FRigUnit_AnimNextNotifyEventBase
{
	GENERATED_BODY()

	static inline const FLazyName EventName = FLazyName("HandleNotifyBegin");

	RIGVM_METHOD()
	UE_API virtual void Execute() override;
	virtual FName GetEventName() const override final { return EventName; }
};


/** Notify Span Handler. Invoked each tick while a span is active. */
USTRUCT(meta=(DisplayName="Handle Notify Tick", Category="Notify Handler", Keywords="Notify,Handler,Tick"))
struct FRigUnit_HandleNotifyTick : public FRigUnit_AnimNextNotifyEventBase
{
	GENERATED_BODY()

	static inline const FLazyName EventName = FLazyName("HandleNotifyTick");

	RIGVM_METHOD()
	UE_API virtual void Execute() override;
	virtual FName GetEventName() const override final { return EventName; }
};


/** Notify Span Handler. Invoked when a span ends (No longer in active ticks). */
USTRUCT(meta=(DisplayName="Handle Notify End", Category="Notify Handler", Keywords="Notify,Handler,End"))
struct FRigUnit_HandleNotifyEnd : public FRigUnit_AnimNextNotifyEventBase
{
	GENERATED_BODY()

	static inline const FLazyName EventName = FLazyName("HandleNotifyEnd");

	RIGVM_METHOD()
	UE_API virtual void Execute() override;
	virtual FName GetEventName() const override final { return EventName; }
};


#undef UE_API
