// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StandardActions/SubsonicAction_GeneratorSource.h"

#include "IAudioMixerGeneratorSource.h"
#include "StandardEventSubscribers/SubsonicGeneratorSourceSubscriber.h"
#include "SubsonicDeviceUtils.h"
#include "SubsonicExecutor.h"
#include "SubsonicGeneratorSourceParameterStore.h"
#include "SubsonicHandles.h"
#include "SubsonicParameterStore.h"

namespace UE::Subsonic
{
	void FSubsonicEventAction_GeneratorSourcePlay::Execute(const Core::FSubsonicExecutor& InExecutor, const Core::FActionHandle& InHandle, const Core::FExecutorContext& InContext) const
	{
		using namespace UE::Subsonic::Core;

		static const FName SoundPropName = BindingUtils::MakePathName(
		{
			GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_GeneratorSourcePlay, Context),
			GET_MEMBER_NAME_CHECKED(FGeneratorSourceContext, Sound)
		});

		const TObjectPtr<USoundWave>* Sound = GetParameter<TObjectPtr<USoundWave>>(InContext, SoundPropName);
		if (!Sound || !*Sound)
		{
			return;
		}

		static const FName SourceParamsName = BindingUtils::MakePathName(
		{
			GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_GeneratorSourcePlay, Context),
			GET_MEMBER_NAME_CHECKED(FGeneratorSourceContext, SourceParameters)
		});

		// ResolveParameter (vs GetParameter) overlays any per-bag-entry bindings inside
		// SourceParameters with their store values, so individually-bound parameters
		// inside the bag reach PlaySound correctly.
		const FGeneratorSourceParameterStore SourceParameters = ResolveParameter<FGeneratorSourceParameterStore>(InContext, SourceParamsName);

		const FExecutorScopeKey ScopeKey(InExecutor);
		if (USubsonicGeneratorSourceSubscriber* GeneratorSourceSubscriber = FindDeviceSubsystem<USubsonicGeneratorSourceSubscriber>(ScopeKey))
		{
			switch (Scope)
			{
			case ESubsonicExecutionScope::Global:
				GeneratorSourceSubscriber->PlaySound(Name, **Sound, SourceParameters);
				break;

			case ESubsonicExecutionScope::Executor:
				GeneratorSourceSubscriber->PlaySound(ScopeKey, Name, **Sound, SourceParameters);
				break;

			default:
				checkNoEntry();
			}
		}
	}

#if WITH_EDITOR
	FText FSubsonicEventAction_GeneratorSourcePlay::GetDisplayInfo() const
	{
		if (!Name.IsNone())
		{
			return FText::FromName(Name);
		}

		return Super::GetDisplayInfo();
	}

	void FSubsonicEventAction_GeneratorSourcePlay::OnPostLoad()
	{
		// Have to initialize parameters to ensure subsequent call to rebuild is acting with up-to-date sound instance.
		if (Context.Sound)
		{
			Context.Sound->InitResources();
		}

		Context.RepopulateInterfaceParameterMetadata();
		Context.RemoveStaleParameters();
	}
#endif // WITH_EDITOR

	void FSubsonicEventAction_GeneratorSourceStop::Execute(const Core::FSubsonicExecutor& InExecutor, const Core::FActionHandle& InHandle, const Core::FExecutorContext& InContext) const
	{
		using namespace UE::Subsonic::Core;

		const FExecutorScopeKey ScopeKey(InExecutor);
		if (USubsonicGeneratorSourceSubscriber* GeneratorSourceSubscriber = FindDeviceSubsystem<USubsonicGeneratorSourceSubscriber>(ScopeKey))
		{
			switch (Scope)
			{
			case ESubsonicExecutionScope::Global:
				GeneratorSourceSubscriber->StopSound(Name);
				break;

			case ESubsonicExecutionScope::Executor:
				GeneratorSourceSubscriber->StopSound(ScopeKey, Name);
				break;

			default:
				checkNoEntry();
			}
		}
	}

#if WITH_EDITOR
	FText FSubsonicEventAction_GeneratorSourceStop::GetDisplayInfo() const
	{
		if (!Name.IsNone())
		{
			return FText::FromName(Name);
		}

		return Super::GetDisplayInfo();
	}
#endif // WITH_EDITOR
} // namespace UE::Subsonic
