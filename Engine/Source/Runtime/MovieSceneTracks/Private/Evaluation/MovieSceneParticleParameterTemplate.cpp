// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Evaluation/MovieSceneParticleParameterTemplate.h"
#include "Tracks/MovieSceneParticleParameterTrack.h"
#include "FXCommon.h"
#include "FXSystemComponent.h"
#include "GameFramework/Actor.h"
#include "IMovieScenePlayer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneParticleParameterTemplate)

DECLARE_CYCLE_STAT(TEXT("Particle Parameter Track Token Execute"), MovieSceneEval_ParticleParameterTrack_TokenExecute, STATGROUP_MovieSceneEval);

FMovieSceneCacheParticleParametersDelegate GMovieSceneCacheParticleParametersDelegate;

static UFXSystemComponent* ResolveFXSystemComponent(UObject* Object)
{
	// MovieSceneParticleParameterTrack is Cascade-specific: narrow to UParticleSystemComponent so a
	// Niagara component on the same actor doesn't get driven instead. Niagara parameter tracks have
	// their own template.
	UClass* CascadePSCClass = FCascadeTypeLookup::GetParticleSystemComponentClass();
	if (CascadePSCClass == nullptr)
	{
		return nullptr;
	}
	if (Object && Object->IsA(CascadePSCClass))
	{
		return Cast<UFXSystemComponent>(Object);
	}
	if (AActor* Actor = Cast<AActor>(Object))
	{
		return Cast<UFXSystemComponent>(Actor->FindComponentByClass(CascadePSCClass));
	}
	return nullptr;
}

struct FParticleParameterPreAnimatedToken : IMovieScenePreAnimatedToken
{
	FParticleParameterPreAnimatedToken() = default;
	FParticleParameterPreAnimatedToken(FParticleParameterPreAnimatedToken&&) = default;
	FParticleParameterPreAnimatedToken& operator=(FParticleParameterPreAnimatedToken&&) = default;

	virtual void RestoreState(UObject& Object, const UE::MovieScene::FRestoreStateParams& Params) override
	{
		UFXSystemComponent* FXComponent = Cast<UFXSystemComponent>(&Object);
		if (!FXComponent)
		{
			return;
		}

		for (const TPair<FName, float>& Pair : Snapshot.Scalars)
		{
			FXComponent->SetFloatParameter(Pair.Key, Pair.Value);
		}
		for (const TPair<FName, FVector>& Pair : Snapshot.Vectors)
		{
			FXComponent->SetVectorParameter(Pair.Key, Pair.Value);
		}
		for (const TPair<FName, FLinearColor>& Pair : Snapshot.Colors)
		{
			FXComponent->SetColorParameter(Pair.Key, Pair.Value);
		}
	}

	FMovieSceneParticleParameterSnapshot Snapshot;
};

struct FParticleParameterPreAnimatedTokenProducer : IMovieScenePreAnimatedTokenProducer
{
	virtual IMovieScenePreAnimatedTokenPtr CacheExistingState(UObject& Object) const override
	{
		FParticleParameterPreAnimatedToken Token;
		if (GMovieSceneCacheParticleParametersDelegate.IsBound())
		{
			GMovieSceneCacheParticleParametersDelegate.Execute(&Object, Token.Snapshot);
		}
		return MoveTemp(Token);
	}
};

struct FParticleParameterExecutionToken : IMovieSceneExecutionToken
{
	FParticleParameterExecutionToken() = default;

	FParticleParameterExecutionToken(FParticleParameterExecutionToken&&) = default;
	FParticleParameterExecutionToken& operator=(FParticleParameterExecutionToken&&) = default;

	// Non-copyable
	FParticleParameterExecutionToken(const FParticleParameterExecutionToken&) = delete;
	FParticleParameterExecutionToken& operator=(const FParticleParameterExecutionToken&) = delete;

	virtual void Execute(const FMovieSceneContext& Context, const FMovieSceneEvaluationOperand& Operand, FPersistentEvaluationData& PersistentData, IMovieScenePlayer& Player)
	{
		MOVIESCENE_DETAILED_SCOPE_CYCLE_COUNTER(MovieSceneEval_ParticleParameterTrack_TokenExecute)

		for (TWeakObjectPtr<>& WeakObject : Player.FindBoundObjects(Operand))
		{
			UFXSystemComponent* FXComponent = ResolveFXSystemComponent(WeakObject.Get());
			if (!FXComponent)
			{
				continue;
			}

			Player.SavePreAnimatedState(*FXComponent, TMovieSceneAnimTypeID<FParticleParameterExecutionToken>(), FParticleParameterPreAnimatedTokenProducer());

			for ( const FScalarParameterNameAndValue& ScalarNameAndValue : Values.ScalarValues )
			{
				FXComponent->SetFloatParameter( ScalarNameAndValue.ParameterName, ScalarNameAndValue.Value );
			}
			for ( const FVectorParameterNameAndValue& VectorNameAndValue : Values.VectorValues )
			{
				FXComponent->SetVectorParameter( VectorNameAndValue.ParameterName, VectorNameAndValue.Value );
			}
			for ( const FColorParameterNameAndValue& ColorNameAndValue : Values.ColorValues )
			{
				FXComponent->SetColorParameter( ColorNameAndValue.ParameterName, ColorNameAndValue.Value );
			}
		}
	}

	FEvaluatedParameterSectionValues Values;
};

FMovieSceneParticleParameterSectionTemplate::FMovieSceneParticleParameterSectionTemplate(const UMovieSceneParameterSection& Section, const UMovieSceneParticleParameterTrack& Track)
	: FMovieSceneParameterSectionTemplate(Section)
{
}

void FMovieSceneParticleParameterSectionTemplate::Evaluate(const FMovieSceneEvaluationOperand& Operand, const FMovieSceneContext& Context, const FPersistentEvaluationData& PersistentData, FMovieSceneExecutionTokens& ExecutionTokens) const
{
	FParticleParameterExecutionToken ExecutionToken;

	EvaluateCurves(Context, ExecutionToken.Values);

	ExecutionTokens.Add(MoveTemp(ExecutionToken));
}
