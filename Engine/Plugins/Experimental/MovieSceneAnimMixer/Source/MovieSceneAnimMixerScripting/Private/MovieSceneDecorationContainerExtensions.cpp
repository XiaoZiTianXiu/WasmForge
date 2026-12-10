// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneDecorationContainerExtensions.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "Decorations/IMovieSceneSectionProviderDecoration.h"
#include "Decorations/MovieSceneDecorationContainer.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "IMovieSceneModule.h"
#include "MovieSceneAnimMixerScriptingErrors.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"
#include "Templates/SubclassOf.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneDecorationContainerExtensions)

#define LOCTEXT_NAMESPACE "MovieSceneDecorationContainerExtensions"

namespace UE::MovieScene::Private
{
	// Resolve the host section that owns the channels for this decoration.
	// Section-provider decorations (e.g. RootMotionTargetDecoration,
	// track-level RootMotionSettingsDecoration) own a dedicated host section.
	// Section-level decorations contribute channels to their outer section's
	// proxy, so the outer section is the host.
	static UMovieSceneSection* ResolveDecorationHostSection(UObject* Decoration)
	{
		if (!Decoration)
		{
			return nullptr;
		}

		if (IMovieSceneSectionProviderDecoration* Provider = Cast<IMovieSceneSectionProviderDecoration>(Decoration))
		{
			for (const TObjectPtr<UMovieSceneSection>& Section : Provider->GetSections())
			{
				if (Section)
				{
					return Section;
				}
			}
		}

		// Deliberate fallthrough, including for section-provider decorations that
		// currently host no section. A section-level RootMotionSettingsDecoration
		// implements the provider interface but owns no section of its own - its
		// channels really do live on the outer section's proxy, and
		// test_host_section_for_section_level_settings_is_outer_section asserts
		// exactly that. Returning nullptr here instead breaks it.
		return Decoration->GetTypedOuter<UMovieSceneSection>();
	}
}

namespace
{
	enum class EDecorationSectionCreation : uint8
	{
		Created,
		Declined,
		NotRegistered,
	};

	bool CheckContainerArgument(const UObject* Container, bool bRequireWritable)
	{
		if (!Container)
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Cannot access a null container (Container)"));
			return false;
		}
		return UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Container, bRequireWritable);
	}

	bool CheckDecorationArgument(const UObject* Decoration, bool bRequireWritable)
	{
		if (!Decoration)
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Cannot access a null decoration (Decoration)"));
			return false;
		}
		return UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Decoration, bRequireWritable);
	}

	bool CheckDecorationClassArgument(const UClass* DecorationClass)
	{
		if (!DecorationClass)
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Cannot access a null class (DecorationClass)"));
			return false;
		}
		return UE::MovieSceneAnimMixerScripting::Private::CheckDecorationClassAccess(DecorationClass);
	}

	// Some decorations add a companion decoration to the owning track when they are added, so the track is recorded too.
	void ModifyOwningTrack(UMovieSceneDecorationContainerObject* Container)
	{
		UMovieSceneTrack* OwningTrack = Cast<UMovieSceneTrack>(Container);
		if (!OwningTrack)
		{
			OwningTrack = Container->GetTypedOuter<UMovieSceneTrack>();
		}
		if (OwningTrack)
		{
			OwningTrack->Modify();
		}
	}

	// Only notify a sequencer that is actually editing the sequence the decoration lives in. The current
	// sequencer may be showing an unrelated Level Sequence, or be drilled into a different subsequence,
	// in which case refreshing it does nothing useful and the mutated sequence still wouldn't be refreshed.
	void NotifyFocusedSequenceStructureChanged(const UObject* Decoration)
	{
		if (UMovieSceneSequence* OwningSequence = Decoration->GetTypedOuter<UMovieSceneSequence>())
		{
			if (TSharedPtr<ISequencer> SequencerPtr = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
			{
				if (SequencerPtr->GetFocusedMovieSceneSequence() == OwningSequence)
				{
					SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
				}
			}
		}
	}

	// Creates a section on the provider and registers it, in one undo step. The outermost transaction is
	// cancelled on failure; a nested call leaves cancellation to the transaction's owner.
	EDecorationSectionCreation CreateAndRegisterDecorationSection(
		UObject* Decoration, IMovieSceneSectionProviderDecoration& Provider, UMovieSceneSection*& OutSection)
	{
		OutSection = nullptr;

		// The transaction has to be open BEFORE the section object is created, not just
		// around the list mutation: object creation is itself transactional state. Opening
		// it afterwards would let undo roll the section list back while leaving the freshly
		// created UMovieSceneSection orphaned, and a redo would re-add a list entry whose
		// creation was never recorded.
		const bool bOwnsTransaction = !GEditor || !GEditor->IsTransactionActive();
		FScopedTransaction Transaction(LOCTEXT("ScriptAddDecorationSection", "Add Decoration Section"));
		Decoration->Modify();

		UMovieSceneSection* NewSection = Provider.CreateNewSection();
		if (!NewSection)
		{
			// Some provider decorations only create sections under specific
			// conditions, so a declined creation is not necessarily an error.
			if (bOwnsTransaction)
			{
				Transaction.Cancel();
			}
			return EDecorationSectionCreation::Declined;
		}

		Provider.AddSection(NewSection);

		// AddSection returns void and its base implementation is an empty no-op, so a
		// provider that overrides CreateNewSection but not AddSection silently declines
		// to register. Confirm the section actually landed rather than trusting the call.
		//
		// The cancel below is a best-effort unwind, not a rollback: UTransBuffer::Cancel
		// only discards the undo record, and the section is only known to be absent from
		// GetSections().
		if (!Provider.GetSections().Contains(NewSection))
		{
			if (bOwnsTransaction)
			{
				Transaction.Cancel();
			}
			return EDecorationSectionCreation::NotRegistered;
		}

		// The new section contributes channels, so cached channel proxies and the outliner
		// must be invalidated to pick up the post-add channel set.
		if (UMovieSceneSection* OuterSection = Decoration->GetTypedOuter<UMovieSceneSection>())
		{
			OuterSection->InvalidateChannelProxy();
		}
		NewSection->InvalidateChannelProxy();
		NotifyFocusedSequenceStructureChanged(Decoration);

		OutSection = NewSection;
		return EDecorationSectionCreation::Created;
	}
}

TArray<UClass*> UMovieSceneDecorationContainerExtensions::GetCompatibleDecorations(UMovieSceneDecorationContainerObject* Container)
{
	if (!CheckContainerArgument(Container, false))
	{
		return {};
	}

	TSet<UClass*> ClassSet;
	IMovieSceneModule::Get().GetCompatibleDecorationsForContainer(Container, ClassSet);
	TArray<UClass*> Result;
	for (UClass* DecorationClass : ClassSet)
	{
		if (UE::MovieSceneAnimMixerScripting::Private::IsClassVisible(DecorationClass))
		{
			Result.Add(DecorationClass);
		}
	}
	return Result;
}

TArray<UObject*> UMovieSceneDecorationContainerExtensions::GetDecorations(UMovieSceneDecorationContainerObject* Container)
{
	if (!CheckContainerArgument(Container, false) || !Container)
	{
		return {};
	}

	TArray<UObject*> Result;
	Result.Reserve(Container->GetDecorationEntries().Num());
	Container->ForEachObjectDecoration([&Result](UObject* const InDecoration)
		{
			if (IsValid(InDecoration)
				&& UE::MovieSceneAnimMixerScripting::Private::IsClassVisible(InDecoration->GetClass()))
			{
				Result.Add(InDecoration);
			}
		});
	return Result;
}

UObject* UMovieSceneDecorationContainerExtensions::FindDecoration(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass)
{
	if (!CheckContainerArgument(Container, false) || !CheckDecorationClassArgument(DecorationClass.Get()))
	{
		return nullptr;
	}

	UObject* Result = Container->FindDecoration(DecorationClass);
	return Result && UE::MovieSceneAnimMixerScripting::Private::IsClassVisible(Result->GetClass())
		? Result : nullptr;
}

UObject* UMovieSceneDecorationContainerExtensions::AddDecoration(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;

	if (!Container)
	{
		RaiseScriptError(TEXT("Cannot call AddDecoration on a null container"));
		return nullptr;
	}

	if (DecorationClass.Get() == nullptr)
	{
		RaiseScriptError(TEXT("Cannot call AddDecoration with a null class"));
		return nullptr;
	}

	if (!CheckDecorationObjectAccess(Container, true) || !CheckDecorationClassAccess(DecorationClass.Get()))
	{
		return nullptr;
	}

	if (UObject* ExistingDecoration = Container->FindDecoration(DecorationClass))
	{
		return ExistingDecoration;
	}

	const bool bOwnsTransaction = !GEditor || !GEditor->IsTransactionActive();
	FScopedTransaction Transaction(LOCTEXT("ScriptAddDecoration", "Add Decoration"));
	Container->Modify();
	ModifyOwningTrack(Container);
	UObject* Decoration = Container->GetOrCreateDecoration(DecorationClass);
	if (!Decoration)
	{
		if (bOwnsTransaction)
		{
			Transaction.Cancel();
		}
		RaiseScriptError(TEXT("Unable to add the requested decoration"));
		return nullptr;
	}

	// A section-level decoration contributes channels to its host section. The cached proxy is
	// invalidated before Sequencer is told about the new structure.
	if (UMovieSceneSection* HostSection = UE::MovieScene::Private::ResolveDecorationHostSection(Decoration))
	{
		HostSection->InvalidateChannelProxy();
	}
	NotifyFocusedSequenceStructureChanged(Decoration);
	return Decoration;
}

UObject* UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass)
{
	if (!CheckContainerArgument(Container, true) || !Container || !CheckDecorationClassArgument(DecorationClass.Get()))
	{
		return nullptr;
	}

	if (DecorationClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The decoration class must be nonabstract and not deprecated"));
		return nullptr;
	}

	// One undo step removes the decoration together with the section created for it. Failure cancels the
	// transaction only when this call opened it; a caller's transaction keeps its earlier edits undoable.
	const bool bOwnsTransaction = !GEditor || !GEditor->IsTransactionActive();
	FScopedTransaction Transaction(LOCTEXT("ScriptAddDecorationWithSections", "Add Decoration With Sections"));
	UObject* Decoration = Container->FindDecoration(DecorationClass);
	const bool bCreatedDecoration = !Decoration;
	if (bCreatedDecoration)
	{
		Container->Modify();
		ModifyOwningTrack(Container);
		Decoration = Container->GetOrCreateDecoration(DecorationClass);
		if (!Decoration)
		{
			if (bOwnsTransaction)
			{
				Transaction.Cancel();
			}
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Unable to add the requested decoration"));
			return nullptr;
		}
	}

	// A section-level decoration contributes channels to its host section, so the cached proxy is
	// stale until Sequencer is told about the new structure.
	UMovieSceneSection* HostSection = UE::MovieScene::Private::ResolveDecorationHostSection(Decoration);
	if (bCreatedDecoration)
	{
		if (HostSection)
		{
			HostSection->InvalidateChannelProxy();
		}
		NotifyFocusedSequenceStructureChanged(Decoration);
	}

	IMovieSceneSectionProviderDecoration* Provider = Cast<IMovieSceneSectionProviderDecoration>(Decoration);
	if (Provider && Provider->GetSections().IsEmpty())
	{
		UMovieSceneSection* NewSection = nullptr;
		if (CreateAndRegisterDecorationSection(Decoration, *Provider, NewSection) == EDecorationSectionCreation::NotRegistered)
		{
			// A decoration this call created is removed again; one the caller already had is left as it was.
			if (bCreatedDecoration)
			{
				Container->RemoveDecoration(DecorationClass);
				if (HostSection)
				{
					HostSection->InvalidateChannelProxy();
				}
				NotifyFocusedSequenceStructureChanged(Container);
			}
			if (bOwnsTransaction)
			{
				Transaction.Cancel();
			}
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("The decoration did not register the section it created"));
			return nullptr;
		}
	}
	return Decoration;
}

void UMovieSceneDecorationContainerExtensions::RemoveDecoration(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass)
{
	if (!CheckContainerArgument(Container, true) || !CheckDecorationClassArgument(DecorationClass.Get()))
	{
		return;
	}

	if (UObject* Existing = Container->FindDecoration(DecorationClass))
	{
		// A section-level decoration contributes channels to its host section's cached proxy.
		UMovieSceneSection* HostSection = UE::MovieScene::Private::ResolveDecorationHostSection(Existing);

		FScopedTransaction Transaction(LOCTEXT("ScriptRemoveDecoration", "Remove Decoration"));
		Container->Modify();
		Container->RemoveDecoration(DecorationClass);
		if (HostSection)
		{
			HostSection->InvalidateChannelProxy();
		}
		NotifyFocusedSequenceStructureChanged(Container);
	}
}

TArray<UMovieSceneSection*> UMovieSceneDecorationContainerExtensions::GetDecorationSections(UObject* Decoration)
{
	if (!CheckDecorationArgument(Decoration, false))
	{
		return {};
	}

	IMovieSceneSectionProviderDecoration* Provider = Cast<IMovieSceneSectionProviderDecoration>(Decoration);
	if (!Provider)
	{
		// Not an error: many decoration types don't host sections, so callers
		// can query uniformly without branching on type.
		return TArray<UMovieSceneSection*>();
	}

	TArray<UMovieSceneSection*> Result;
	for (const TObjectPtr<UMovieSceneSection>& Section : Provider->GetSections())
	{
		if (FString AccessError; Section && UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Section, false, AccessError))
		{
			Result.Add(Section);
		}
	}
	return Result;
}

UMovieSceneSection* UMovieSceneDecorationContainerExtensions::CreateAndAddDecorationSection(UObject* Decoration)
{
	if (!Decoration)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("Cannot call CreateAndAddDecorationSection on a null decoration"));
		return nullptr;
	}

	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Decoration, true))
	{
		return nullptr;
	}

	IMovieSceneSectionProviderDecoration* Provider = Cast<IMovieSceneSectionProviderDecoration>(Decoration);
	if (!Provider)
	{
		// Not an error: many decoration types don't host sections, so a generic
		// caller (e.g. add_decoration) can invoke this without branching on type.
		return nullptr;
	}

	if (!Provider->SupportsMultipleSections() && !Provider->GetSections().IsEmpty())
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(FString::Printf(
			TEXT("CreateAndAddDecorationSection: %s hosts only one section and already has it"), *Decoration->GetClass()->GetName()));
		return nullptr;
	}

	UMovieSceneSection* NewSection = nullptr;
	if (CreateAndRegisterDecorationSection(Decoration, *Provider, NewSection) == EDecorationSectionCreation::NotRegistered)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(
			TEXT("CreateAndAddDecorationSection: the decoration did not register the new section; returning null rather than an orphaned section"));
	}
	return NewSection;
}

UMovieSceneSection* UMovieSceneDecorationContainerExtensions::GetDecorationHostSection(UObject* Decoration)
{
	if (!CheckDecorationArgument(Decoration, false))
	{
		return nullptr;
	}
	UMovieSceneSection* HostSection = UE::MovieScene::Private::ResolveDecorationHostSection(Decoration);
	return !HostSection || UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(HostSection, false)
		? HostSection : nullptr;
}

TArray<UMovieSceneScriptingChannel*> UMovieSceneDecorationContainerExtensions::GetDecorationChannels(UObject* Decoration)
{
	if (!CheckDecorationArgument(Decoration, false))
	{
		return {};
	}

	UMovieSceneSection* HostSection = UE::MovieScene::Private::ResolveDecorationHostSection(Decoration);
	if (!HostSection)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(
			TEXT("GetDecorationChannels: could not resolve a host section for this decoration"));
		return {};
	}
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(HostSection, false))
	{
		return {};
	}

	// Decoration channels live on the host section's combined proxy, so the full set comes
	// straight from the shared SequencerScripting path. The AnimMixer-specific
	// FMovieSceneByteChannelDefaultOnly channels are contributed by the custom-channels
	// callback this module registers at startup, so they appear here too.
	return UMovieSceneSectionExtensions::GetAllChannels(HostSection);
}

#undef LOCTEXT_NAMESPACE
