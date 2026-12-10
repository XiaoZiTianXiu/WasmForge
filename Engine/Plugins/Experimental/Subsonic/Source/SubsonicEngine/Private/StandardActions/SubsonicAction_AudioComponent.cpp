// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StandardActions/SubsonicAction_AudioComponent.h"

#include "Components/AudioComponent.h"
#include "IAudioModulation.h"
#include "Internationalization/Internationalization.h"
#include "StandardEventSubscribers/AudioComponentEventSubscriber.h"
#include "SubsonicDeviceUtils.h"
#include "SubsonicExecutor.h"
#include "SubsonicHandles.h"


#define LOCTEXT_NAMESPACE "SubsonicActions"

namespace UE::Subsonic
{
	namespace AudioComponentPrivate
	{
		UAudioComponent* AddScopedComponent(const Core::FExecutorScopeKey& InKey, ESubsonicExecutionScope Scope, FName Name)
		{
			UAudioComponent* Component = nullptr;
			if (USubsonicAudioComponentSubscriber* AudioComponentSubscriber = FindDeviceSubsystem<USubsonicAudioComponentSubscriber>(InKey))
			{
				switch (Scope)
				{
					case ESubsonicExecutionScope::Global:
					{
						Component = AudioComponentSubscriber->AddComponent(Name);
					}
					break;

					case ESubsonicExecutionScope::Executor:
					{
						Component = AudioComponentSubscriber->AddComponent(InKey, Name);
					}
					break;
				}
			}

			return Component;
		}

		UAudioComponent* FindScopedComponent(const Core::FExecutorScopeKey& InKey, ESubsonicExecutionScope Scope, FName Name)
		{
			UAudioComponent* Component = nullptr;
			if (USubsonicAudioComponentSubscriber* AudioComponentSubscriber = FindDeviceSubsystem<USubsonicAudioComponentSubscriber>(InKey))
			{
				switch (Scope)
				{
					case ESubsonicExecutionScope::Global:
					{
						Component = AudioComponentSubscriber->FindComponent(Name);
					}
					break;

					case ESubsonicExecutionScope::Executor:
					{
						Component = AudioComponentSubscriber->FindComponent(InKey, Name);
					}
					break;
				}
			}

			return Component;
		}

		UAudioComponent* AccessComponent(const Core::FExecutorScopeKey& InKey, ESubsonicAudioComponentAccess Access, ESubsonicExecutionScope Scope, FName Name)
		{
			UAudioComponent* Component = nullptr;
			if (Access == ESubsonicAudioComponentAccess::Find || Access == ESubsonicAudioComponentAccess::FindOrAdd)
			{
				Component = FindScopedComponent(InKey, Scope, Name);
			}

			bool bAddNewComponent = Access == ESubsonicAudioComponentAccess::Add;
			if (Access == ESubsonicAudioComponentAccess::FindOrAdd)
			{
				// Didn't find an existing component above, so attempt
				// to make one if set to find or add even if access not set to 'Add'.
				if (!Component)
				{
					bAddNewComponent = true;
				}
			}

			if (bAddNewComponent)
			{
				Component = AddScopedComponent(InKey, Scope, Name);
			}

			return Component;
		}
	} // namespace AudioComponentPrivate

	void FSubsonicEventAction_AudioComponentModify::Execute(const Core::FSubsonicExecutor& InExecutor, const Core::FActionHandle& InHandle, const Core::FExecutorContext& InContext) const
	{
		const Core::FExecutorScopeKey ScopeKey(InExecutor);
		if (UAudioComponent* AudioComponent = AudioComponentPrivate::AccessComponent(ScopeKey, Access, Scope, Name))
		{
			// Build a per-modifier path prefix that includes the array index, so a binding
			// authored on a specific modifier (path "Modifiers[1].Sound") resolves only when
			// modifier 1 runs, not its siblings.
			static const FString ModifiersName = GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_AudioComponentModify, Modifiers).ToString();
			for (int32 Index = 0; Index < Modifiers.Num(); ++Index)
			{
				if (const FSubsonicEventAction_AudioComponentModifierBase* ModPtr = Modifiers[Index].GetPtr())
				{
					const FName IndexedPrefix(*FString::Printf(TEXT("%s[%d]"), *ModifiersName, Index));
					const FAudioComponentModifierContext ModifierContext(*this, IndexedPrefix, InContext);
					ModPtr->Execute(InExecutor, *AudioComponent, ModifierContext);
				}
			}
		}
	}

#if WITH_EDITOR
	FText FSubsonicEventAction_AudioComponentModify::GetDisplayInfo() const
	{
		FText NameText = FText::FromName(Name);
		if (NameText.IsEmptyOrWhitespace())
		{
			NameText = Super::GetDisplayInfo();
		}

		if (!Modifiers.IsEmpty())
		{
			if (const UScriptStruct* ModifierStruct = Modifiers[0].GetScriptStruct())
			{
				if (ModifierStruct&& Modifiers.Num() > 1)
				{
					return FText::Format(LOCTEXT("AudioComponentModifierListDisplaySinglePlusInfo_Format", "{0} ('{1}' and {2} more)"),
						NameText,
						ModifierStruct->GetDisplayNameText(),
						FText::AsNumber(Modifiers.Num() - 1));
				}

				return FText::Format(LOCTEXT("AudioComponentModifierListDisplayInfoSingle_Format", "{0} ({1})"),
					NameText,
					ModifierStruct->GetDisplayNameText());
			}

			return FText::Format(LOCTEXT("AudioComponentModifierListDisplayInfoNum_Format", "{0} ({1} modifiers)"),
				NameText,
				FText::AsNumber(Modifiers.Num()));
		}

		return NameText;
	}

	FText FSubsonicEventAction_AudioComponentPlay::GetDisplayInfo() const
	{
		if (!Name.IsNone())
		{
			if (Sound != nullptr)
			{
				return FText::Format(LOCTEXT("AudioComponentPlay_DisplayInfoFormat", "{0} ({1})"), FText::FromName(Name), FText::FromName(Sound->GetFName()));
			}

			return FText::FromName(Name);
		}

		return Super::GetDisplayInfo();
	}
#endif // WITH_EDITOR

	void FSubsonicEventAction_AudioComponentPlay::Execute(const Core::FSubsonicExecutor& InExecutor, const Core::FActionHandle& InHandle, const Core::FExecutorContext& InContext) const
	{
		using namespace UE::Subsonic::Core;

		static const FName SoundPropName = BindingUtils::MakePathName(
		{
			GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_AudioComponentPlay, Sound)
		});

		const TObjectPtr<USoundBase>* ResolvedSound = GetParameter<TObjectPtr<USoundBase>>(InContext, SoundPropName);
		if (!ResolvedSound || !*ResolvedSound)
		{
			return;
		}

		const FExecutorScopeKey ScopeKey(InExecutor);
		if (UAudioComponent* AudioComponent = AudioComponentPrivate::AccessComponent(ScopeKey, Access, Scope, Name))
		{
			AudioComponent->SetSound(*ResolvedSound);
			AudioComponent->Play();
		}
	}

	void FSubsonicEventAction_AudioComponentStop::Execute(const Core::FSubsonicExecutor& InExecutor, const Core::FActionHandle& InHandle, const Core::FExecutorContext& InContext) const
	{
		const Core::FExecutorScopeKey ScopeKey(InExecutor);
		if (UAudioComponent* AudioComponent = AudioComponentPrivate::FindScopedComponent(ScopeKey, Scope, Name))
		{
			AudioComponent->Stop();
		}
	}

#if WITH_EDITOR
	FText FSubsonicEventAction_AudioComponentStop::GetDisplayInfo() const
	{
		if (!Name.IsNone())
		{
			return FText::FromName(Name);
		}

		return Super::GetDisplayInfo();
	}
#endif // WITH_EDITOR

	void FSubsonicEventAction_AudioComponentModifier_ExecuteOnFinished::Execute(const Core::FSubsonicExecutor& InExecutor, UAudioComponent& AudioComponent, const FAudioComponentModifierContext& InContext) const
	{
		static const FName EventPropName = GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_AudioComponentModifier_ExecuteOnFinished, Event);

		const FGameplayTag* ResolvedEvent = GetParameter<FGameplayTag>(InContext, EventPropName, StaticStruct());
		if (!ResolvedEvent || !ResolvedEvent->IsValid())
		{
			return;
		}

		AudioComponent.OnAudioFinishedNative.Remove(ActiveDelegate);
		ActiveDelegate = AudioComponent.OnAudioFinishedNative.AddLambda([ExecWeakPtr = InExecutor.AsWeak(), EventName = ResolvedEvent->GetTagName()](UAudioComponent* Component)
		{
			if (TSharedPtr<const Core::FSubsonicExecutor> ExecPtr = ExecWeakPtr.Pin())
			{
				ExecPtr->ExecuteEvent(EventName, { });
			}
		});
	}

	void FSubsonicEventAction_AudioComponentModifier_Play::Execute(const Core::FSubsonicExecutor& InExecutor, UAudioComponent& AudioComponent, const FAudioComponentModifierContext& InContext) const
	{
		static const FName StartTimePropName = GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_AudioComponentModifier_Play, StartTime);

		const float* ResolvedStartTime = GetParameter<float>(InContext, StartTimePropName, StaticStruct());
		if (!ResolvedStartTime)
		{
			return;
		}

		AudioComponent.Play(*ResolvedStartTime);
	}

	void FSubsonicEventAction_AudioComponentModifier_SetAttenuation::Execute(const Core::FSubsonicExecutor& InExecutor, UAudioComponent& AudioComponent, const FAudioComponentModifierContext& InContext) const
	{
		static const FName AttenuationPropName = GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_AudioComponentModifier_SetAttenuation, Attenuation);

		const TObjectPtr<USoundAttenuation>* ResolvedAttenuation = GetParameter<TObjectPtr<USoundAttenuation>>(InContext, AttenuationPropName, StaticStruct());
		if (!ResolvedAttenuation)
		{
			return;
		}

		AudioComponent.SetAttenuationSettings(*ResolvedAttenuation);
	}

	void FSubsonicEventAction_AudioComponentModifier_SetConcurrency::Execute(const Core::FSubsonicExecutor& InExecutor, UAudioComponent& AudioComponent, const FAudioComponentModifierContext& InContext) const
	{
		AudioComponent.ConcurrencySet = Concurrency;
	}

	void FSubsonicEventAction_AudioComponentModifier_SetModulationRouting::Execute(const Core::FSubsonicExecutor& InExecutor, UAudioComponent& AudioComponent, const FAudioComponentModifierContext& InContext) const
	{
		TSet<USoundModulatorBase*> ModulatorSet;
		Algo::Transform(Modulators, ModulatorSet, [](const TObjectPtr<USoundModulatorBase>& Modulator) { return Modulator.Get(); });
		AudioComponent.SetModulationRouting(ModulatorSet, Destination, RoutingMethod);
	}

	void FSubsonicEventAction_AudioComponentModifier_SetSound::Execute(const Core::FSubsonicExecutor& InExecutor, UAudioComponent& AudioComponent, const FAudioComponentModifierContext& InContext) const
	{
		static const FName SoundPropName = GET_MEMBER_NAME_CHECKED(FSubsonicEventAction_AudioComponentModifier_SetSound, Sound);

		const TObjectPtr<USoundBase>* ResolvedSound = GetParameter<TObjectPtr<USoundBase>>(InContext, SoundPropName, StaticStruct());
		if (!ResolvedSound || !*ResolvedSound)
		{
			return;
		}

		AudioComponent.SetSound(*ResolvedSound);
	}

	void FSubsonicEventAction_AudioComponentModifier_Stop::Execute(const Core::FSubsonicExecutor& InExecutor, UAudioComponent& AudioComponent, const FAudioComponentModifierContext& InContext) const
	{
		AudioComponent.Stop();
	}
} // namespace UE::Subsonic
#undef LOCTEXT_NAMESPACE // SubsonicActions
