// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notify/UAFNotifyHandler.h"
#include "AnimNextExecuteContext.h"
#include "RigVMCore/RigVMRegistry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotifyHandler)

#if WITH_EDITOR
#include "Engine/ExternalAssetDependencyGatherer.h"
#include "RigVMModel/RigVMClient.h"
REGISTER_ASSETDEPENDENCY_GATHERER(FExternalAssetDependencyGatherer, UUAFNotifyHandler);
#endif // WITH_EDITOR

namespace UE::UAF::Notify::Private
{
	// Register NotifyClass with the RigVM type registry so its pins resolve.
	static void RegisterNotifyClassWithRigVMIfNeeded(UClass* InNotifyClass)
	{
		if (InNotifyClass == nullptr)
		{
			return;
		}

		FRigVMRegistry& Registry = FRigVMRegistry::Get();
		if (Registry.GetTypeIndex(FRigVMTemplateArgumentType(InNotifyClass)) != INDEX_NONE)
		{
			return;
		}

		const TPair<UClass*, FRigVMRegistry::ERegisterObjectOperation> Registration(InNotifyClass, FRigVMRegistry::ERegisterObjectOperation::ClassAndParents);
		Registry.RegisterObjectTypes(MakeArrayView(&Registration, 1));
		Registry.RefreshEngineTypes();
	}
}

UUAFNotifyHandler::UUAFNotifyHandler(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ExtendedExecuteContext.SetContextPublicDataStruct(FAnimNextExecuteContext::StaticStruct());
}

void UUAFNotifyHandler::PostLoad()
{
	Super::PostLoad();
	UE::UAF::Notify::Private::RegisterNotifyClassWithRigVMIfNeeded(NotifyClass.LoadSynchronous());
}

#if WITH_EDITOR
void UUAFNotifyHandler::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UUAFNotifyHandler, NotifyClass))
	{
		UE::UAF::Notify::Private::RegisterNotifyClassWithRigVMIfNeeded(NotifyClass.LoadSynchronous());

		// Recompile so the class switch re-attaches the trait and re-emits pins.
		if (IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData))
		{
			ClientHost->RequestAutoVMRecompilation();
		}
	}
	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif

TSoftClassPtr<UObject> UUAFNotifyHandler::GetNotifyClass() const
{
	return NotifyClass;
}

void UUAFNotifyHandler::SetNotifyClass(const TSoftClassPtr<UObject>& InNotifyClass)
{
	NotifyClass = InNotifyClass;
}

EUAFNotifyFilterMode UUAFNotifyHandler::GetFilterMode() const
{
	return FilterMode;
}

void UUAFNotifyHandler::SetFilterMode(EUAFNotifyFilterMode InFilterMode)
{
	FilterMode = InFilterMode;
}

float UUAFNotifyHandler::GetDebounceTime() const
{
	return DebounceTime;
}

void UUAFNotifyHandler::SetDebounceTime(float InDebounceTime)
{
	DebounceTime = InDebounceTime;
}

EUAFNotifyStateSwitchBehavior UUAFNotifyHandler::GetStateSwitchBehavior() const
{
	return StateSwitchBehavior;
}

void UUAFNotifyHandler::SetStateSwitchBehavior(EUAFNotifyStateSwitchBehavior InStateSwitchBehavior)
{
	StateSwitchBehavior = InStateSwitchBehavior;
}

bool UUAFNotifyHandler::GetShouldPredictNotify() const
{
	// Immediate dispatch always consumes the predicted look-ahead.
	return bShouldPredictNotify || bImmediateNotify;
}

void UUAFNotifyHandler::SetShouldPredictNotify(bool bInShouldPredictNotify)
{
	bShouldPredictNotify = bInShouldPredictNotify;
}

bool UUAFNotifyHandler::GetIsImmediate() const
{
	return bImmediateNotify;
}

void UUAFNotifyHandler::SetIsImmediate(bool bInImmediateNotify)
{
	bImmediateNotify = bInImmediateNotify;
}
