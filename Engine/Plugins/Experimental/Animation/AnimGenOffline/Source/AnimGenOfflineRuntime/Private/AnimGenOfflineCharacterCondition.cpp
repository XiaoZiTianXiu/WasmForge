// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterCondition.h"
#include "AnimGenOfflineComponentLocator.h"

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineResolvedCharacter.h"
#include "EntitySystem/MovieSceneSharedPlaybackState.h"
#include "GameFramework/Actor.h"
#include "Components/SkeletalMeshComponent.h"
#include "MovieSceneSection.h"
#include "MovieScene.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineCharacterCondition)

void UAnimGenOfflineCharacterCondition::Install(UMovieSceneSection& Owner, UAnimGenOfflineGeneratorSection& Source, const FString& Identity, bool bRequireGeneratedAnimation)
{
	UAnimGenOfflineCharacterCondition* Condition = Cast<UAnimGenOfflineCharacterCondition>(Owner.ConditionContainer.Condition);
	if (!Condition)
	{
		Condition = NewObject<UAnimGenOfflineCharacterCondition>(&Owner, NAME_None, bRequireGeneratedAnimation ? RF_NoFlags : RF_Transactional);
		Condition->AdditionalCondition = Owner.ConditionContainer.Condition;
		Owner.ConditionContainer.Condition = Condition;
	}
	if (!bRequireGeneratedAnimation)
	{
		Condition->Modify();
	}
	Condition->SourceSection = &Source;
	Condition->ExpectedIdentity = Identity;
	Condition->bRequireGeneratedAnimation = bRequireGeneratedAnimation;
}

bool UAnimGenOfflineCharacterCondition::MatchesActor(AActor& Actor) const
{
	const UAnimGenOfflineGeneratorSection* Source = SourceSection;
	if (!Source || !Source->HasExplicitMainMesh() || ExpectedIdentity.IsEmpty() ||
		(bRequireGeneratedAnimation && (Source->RequiresMainMeshBake() || !Source->GetAnimSequence())))
	{
		return false;
	}
	UE::AnimGenOffline::FAnimGenOfflineResolvedCharacter Context;
	FText Error;
	return UE::AnimGenOffline::FAnimGenOfflineResolvedCharacter::Inspect(Actor, Source->GetMainMeshLocator(), Context, Error) &&
		Context.ComponentToActor.Equals(Source->GetMainMeshToActor(), 0.001f) &&
		Context.Identity + TEXT(":") == ExpectedIdentity;
}

bool UAnimGenOfflineCharacterCondition::EvaluateConditionInternal(FGuid BindingGuid, FMovieSceneSequenceID SequenceID, TSharedRef<const UE::MovieScene::FSharedPlaybackState> SharedPlaybackState) const
{
	const UAnimGenOfflineGeneratorSection* Source = SourceSection;
	const UMovieSceneSection* Owner = GetTypedOuter<UMovieSceneSection>();
	if (!Source || !Owner || Owner->GetTypedOuter<UMovieScene>() != Source->GetMovieScene())
	{
		return false;
	}
	AActor* CharacterActor = nullptr;
	for (const TWeakObjectPtr<UObject>& BoundObject : SharedPlaybackState->FindBoundObjects(Source->GetBindingGuid(), SequenceID))
	{
		AActor* Actor = Cast<AActor>(BoundObject.Get());
		if (!Actor || CharacterActor)
		{
			return false;
		}
		CharacterActor = Actor;
	}
	if (!CharacterActor || !MatchesActor(*CharacterActor))
	{
		return false;
	}
	USkeletalMeshComponent* MainMesh = Source->GetMainMeshLocator().ResolveComponent(*CharacterActor);
	const TArrayView<TWeakObjectPtr<UObject>> Components = Source->GetMainMeshBinding().ResolveBoundObjects(SequenceID, SharedPlaybackState);
	if (!MainMesh || Components.Num() != 1 || Components[0].Get() != MainMesh)
	{
		return false;
	}
	if (BindingGuid != Source->GetBindingGuid() && BindingGuid != Source->GetMainMeshBinding().GetGuid())
	{
		const TArrayView<TWeakObjectPtr<UObject>> OwnerObjects = SharedPlaybackState->FindBoundObjects(BindingGuid, SequenceID);
		if (OwnerObjects.Num() != 1 || OwnerObjects[0].Get() != MainMesh)
		{
			return false;
		}
	}
	return !AdditionalCondition || AdditionalCondition->EvaluateCondition(BindingGuid, SequenceID, SharedPlaybackState);
}

EMovieSceneConditionScope UAnimGenOfflineCharacterCondition::GetScopeInternal() const
{
	return EMovieSceneConditionScope::OwnerObject;
}

EMovieSceneConditionCheckFrequency UAnimGenOfflineCharacterCondition::GetCheckFrequencyInternal() const
{
	return EMovieSceneConditionCheckFrequency::OnTick;
}
