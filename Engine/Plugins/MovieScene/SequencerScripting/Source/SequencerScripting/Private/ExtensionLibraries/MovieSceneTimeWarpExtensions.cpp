// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneTimeWarpExtensions.h"
#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#endif
#include "Modules/ModuleManager.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "SequencerScriptingAccess.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/Stack.h"
#include "UObject/UObjectIterator.h"
#include "Variants/MovieSceneTimeWarpGetter.h"
#include "Variants/MovieSceneTimeWarpVariant.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneTimeWarpExtensions)


double UMovieSceneTimeWarpExtensions::Conv_TimeWarpVariantToPlayRate(const FMovieSceneTimeWarpVariant& TimeWarp)
{
	if (TimeWarp.GetType() == EMovieSceneTimeWarpType::FixedPlayRate)
	{
		return TimeWarp.AsFixedPlayRate();
	}

	FFrame::KismetExecutionMessage(TEXT("The specified TimeWarp is not a fixed play rate"), ELogVerbosity::Error);
	return 1.f;
}

FMovieSceneTimeWarpVariant UMovieSceneTimeWarpExtensions::Conv_PlayRateToTimeWarpVariant(double ConstantPlayRate)
{
	return FMovieSceneTimeWarpVariant(ConstantPlayRate);
}

double UMovieSceneTimeWarpExtensions::ToFixedPlayRate(const FMovieSceneTimeWarpVariant& TimeWarp)
{
	return Conv_TimeWarpVariantToPlayRate(TimeWarp);
}

void UMovieSceneTimeWarpExtensions::SetFixedPlayRate(FMovieSceneTimeWarpVariant& TimeWarp, double FixedPlayRate)
{
	TimeWarp.Set(FixedPlayRate);
}

void UMovieSceneTimeWarpExtensions::BreakTimeWarp(const FMovieSceneTimeWarpVariant& TimeWarp, double& FixedPlayRate)
{
	if (TimeWarp.GetType() == EMovieSceneTimeWarpType::FixedPlayRate)
	{
		FixedPlayRate = TimeWarp.AsFixedPlayRate();
	}
}

FMovieSceneTimeWarpVariant UMovieSceneTimeWarpExtensions::MakeTimeWarp(double FixedPlayRate)
{
	return FMovieSceneTimeWarpVariant(FixedPlayRate);
}

namespace
{
	FMovieSceneTimeWarpVariant* GetAccessibleTimeWarp(UMovieSceneSection* Section, bool bRequireWritable, const TCHAR* NullMessage)
	{
		if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, bRequireWritable, NullMessage))
		{
			return nullptr;
		}
		FMovieSceneTimeWarpVariant* TimeWarp = Section->GetTimeWarp();
		if (!TimeWarp)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s has no time warp"), *Section->GetClass()->GetName()));
		}
		return TimeWarp;
	}
}

TArray<TSubclassOf<UMovieSceneTimeWarpGetter>> UMovieSceneTimeWarpExtensions::GetTimeWarpClasses()
{
	TArray<UClass*> Candidates;
#if WITH_EDITOR
	// Like the editor's time warp menu, find derived classes through the asset registry so Blueprint time warps that are not loaded yet are listed.
	// Each one is loaded here, since the result holds classes rather than paths.
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	const FTopLevelAssetPath BaseClassPath(UMovieSceneTimeWarpGetter::StaticClass());
	TSet<FTopLevelAssetPath> DerivedClassPaths;
	AssetRegistry.GetDerivedClassNames({ BaseClassPath }, TSet<FTopLevelAssetPath>(), DerivedClassPaths);
	DerivedClassPaths.Remove(BaseClassPath);
	for (const FTopLevelAssetPath& ClassPath : DerivedClassPaths)
	{
		if (UClass* Class = FSoftClassPath(ClassPath.ToString()).TryLoadClass<UMovieSceneTimeWarpGetter>())
		{
			Candidates.Add(Class);
		}
	}
#else
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (It->IsChildOf(UMovieSceneTimeWarpGetter::StaticClass()))
		{
			Candidates.Add(*It);
		}
	}
#endif

	TArray<TSubclassOf<UMovieSceneTimeWarpGetter>> Classes;
	for (UClass* Class : Candidates)
	{
		if (Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			continue;
		}
#if WITH_EDITORONLY_DATA
		// The editor's time warp menu leaves hidden classes out.
		if (Class->HasMetaData(TEXT("Hidden")))
		{
			continue;
		}
#endif
		Classes.Add(Class);
	}
	return Classes;
}

EMovieSceneTimeWarpType UMovieSceneTimeWarpExtensions::GetTimeWarpType(UMovieSceneSection* Section)
{
	const FMovieSceneTimeWarpVariant* TimeWarp = GetAccessibleTimeWarp(Section, false, TEXT("Cannot call GetTimeWarpType on a null section"));
	return TimeWarp ? TimeWarp->GetType() : EMovieSceneTimeWarpType::FixedPlayRate;
}

TSubclassOf<UMovieSceneTimeWarpGetter> UMovieSceneTimeWarpExtensions::GetCustomTimeWarpClass(UMovieSceneSection* Section)
{
	const FMovieSceneTimeWarpVariant* TimeWarp = GetAccessibleTimeWarp(Section, false, TEXT("Cannot call GetCustomTimeWarpClass on a null section"));
	if (!TimeWarp || TimeWarp->GetType() != EMovieSceneTimeWarpType::Custom)
	{
		return nullptr;
	}
	const UMovieSceneTimeWarpGetter* Getter = TimeWarp->AsCustom();
	return Getter ? Getter->GetClass() : nullptr;
}

void UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(UMovieSceneSection* Section, TSubclassOf<UMovieSceneTimeWarpGetter> TimeWarpClass)
{
	FMovieSceneTimeWarpVariant* TimeWarp = GetAccessibleTimeWarp(Section, true, TEXT("Cannot call SetCustomTimeWarp on a null section"));
	if (!TimeWarp)
	{
		return;
	}
	if (!GetTimeWarpClasses().Contains(TimeWarpClass))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s is not a time warp class; use GetTimeWarpClasses"), *GetNameSafe(TimeWarpClass.Get())));
		return;
	}

	Section->Modify();
	UObject* GetterOuter = Section->GetTypedOuter<UMovieSceneSequence>();
	UMovieSceneTimeWarpGetter* Getter = NewObject<UMovieSceneTimeWarpGetter>(GetterOuter ? GetterOuter : Section, TimeWarpClass.Get(), NAME_None, RF_Transactional);
	Getter->InitializeDefaults(Section);
	TimeWarp->Set(Getter);
	Section->InvalidateChannelProxy();
}

double UMovieSceneTimeWarpExtensions::GetSectionPlayRate(UMovieSceneSection* Section)
{
	const FMovieSceneTimeWarpVariant* TimeWarp = GetAccessibleTimeWarp(Section, false, TEXT("Cannot call GetSectionPlayRate on a null section"));
	if (!TimeWarp)
	{
		return 1.0;
	}
	// A held frame does not advance, and a zero play rate is stored as one.
	if (TimeWarp->GetType() == EMovieSceneTimeWarpType::FixedTime)
	{
		return 0.0;
	}
	if (TimeWarp->GetType() != EMovieSceneTimeWarpType::FixedPlayRate)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The section does not use a fixed play rate; use GetTimeWarpType"));
		return 1.0;
	}
	return TimeWarp->AsFixedPlayRate();
}

void UMovieSceneTimeWarpExtensions::SetSectionPlayRate(UMovieSceneSection* Section, double PlayRate)
{
	FMovieSceneTimeWarpVariant* TimeWarp = GetAccessibleTimeWarp(Section, true, TEXT("Cannot call SetSectionPlayRate on a null section"));
	if (!TimeWarp)
	{
		return;
	}
	if (!FMath::IsFinite(PlayRate))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Play rate must be finite"));
		return;
	}

	Section->Modify();
	TimeWarp->Set(PlayRate);
	Section->InvalidateChannelProxy();
}
