// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	/**
	 * A level sequence in a package under a unique content folder, so tests can deny its folder to the editor. Holds one
	 * bool section with one key at tick 2000. Section is null when the editor refused to add the bool track.
	 */
	struct FChannelAssetFixture
	{
		FChannelAssetFixture()
			: AssetTools(FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get())
			, Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/ChannelPermissions/%s"), *Owner.ToString()))
		{
			UPackage* Package = CreatePackage(*(FolderPath + TEXT("/Sequence")));
			Sequence.Reset(NewObject<ULevelSequence>(Package, "Sequence", RF_Public | RF_Standalone));
			Sequence->Initialize();
			Track.Reset(Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>());
			if (Track)
			{
				Section.Reset(Cast<UMovieSceneBoolSection>(Track->CreateNewSection()));
			}
			if (Section)
			{
				Track->AddSection(*Section.Get());
				Section->GetChannel().GetData().AddKey(FFrameNumber(2000), true);
			}
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}

		~FChannelAssetFixture()
		{
			AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
			AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}

		IAssetTools& AssetTools;
		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneBoolTrack> Track;
		TStrongObjectPtr<UMovieSceneBoolSection> Section;
	};

	/**
	 * Adds a track of type TTrack to MovieScene with one new section of type TSection. Returns null when the editor's
	 * track filter rejects the track class, so callers check the result.
	 */
	template<typename TSection, typename TTrack>
	TSection* AddChannelSection(UMovieScene* MovieScene)
	{
		TTrack* Track = MovieScene->AddTrack<TTrack>();
		if (!Track)
		{
			return nullptr;
		}
		TSection* Section = Cast<TSection>(Track->CreateNewSection());
		if (Section)
		{
			Track->AddSection(*Section);
		}
		return Section;
	}

	/**
	 * Name of the only channel of a section. A section with several channels (or none, or one that cannot be read) adds an
	 * error to the running test and returns NAME_None; a lone unnamed channel is also NAME_None.
	 */
	inline FName OnlyChannelName(UMovieSceneSection* Section)
	{
		const TArray<FString> Names = UMovieSceneSectionExtensions::GetChannelNames(Section);
		if (Names.Num() != 1)
		{
			if (FAutomationTestBase* CurrentTest = FAutomationTestFramework::Get().GetCurrentTest())
			{
				CurrentTest->AddError(FString::Printf(TEXT("Expected exactly one channel but found %d"), Names.Num()));
			}
			return NAME_None;
		}
		return FName(*Names[0]);
	}

	/**
	 * Calls a UFUNCTION by name on an object whose C++ class is private to the SequencerScripting module. Text arguments are
	 * imported with the property's own text format and object arguments are set directly; omitted parameters keep their zero
	 * value. Returns the function's object return value, or null.
	 */
	inline UObject* CallReflected(UObject* Target, const TCHAR* FunctionName, const TMap<FName, FString>& TextArguments,
		const TMap<FName, UObject*>& ObjectArguments = {})
	{
		UFunction* Function = Target->FindFunction(FunctionName);
		if (!Function)
		{
			return nullptr;
		}
		FStructOnScope Parameters(Function);
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			void* Address = It->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory());
			if (const FString* Text = TextArguments.Find(It->GetFName()))
			{
				It->ImportText_Direct(**Text, Address, nullptr, PPF_None);
			}
			else if (UObject* const* ObjectArgument = ObjectArguments.Find(It->GetFName()))
			{
				CastFieldChecked<FObjectProperty>(*It)->SetObjectPropertyValue(Address, *ObjectArgument);
			}
		}
		Target->ProcessEvent(Function, Parameters.GetStructMemory());
		if (const FObjectProperty* ReturnProperty = CastField<FObjectProperty>(Function->GetReturnProperty()))
		{
			return ReturnProperty->GetObjectPropertyValue(ReturnProperty->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()));
		}
		return nullptr;
	}

	/** CallReflected for a function with a bool return value; false when the function does not exist. */
	inline bool CallReflectedBool(UObject* Target, const TCHAR* FunctionName, const TMap<FName, FString>& TextArguments)
	{
		UFunction* Function = Target->FindFunction(FunctionName);
		if (!Function)
		{
			return false;
		}
		FStructOnScope Parameters(Function);
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (const FString* Text = TextArguments.Find(It->GetFName()))
			{
				It->ImportText_Direct(**Text, It->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()), nullptr, PPF_None);
			}
		}
		Target->ProcessEvent(Function, Parameters.GetStructMemory());
		const FBoolProperty* ReturnProperty = CastField<FBoolProperty>(Function->GetReturnProperty());
		return ReturnProperty && ReturnProperty->GetPropertyValue(ReturnProperty->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()));
	}

	/** Text of an FFrameNumber property value. */
	inline FString FrameText(int32 Frame)
	{
		return FString::Printf(TEXT("(Value=%d)"), Frame);
	}
}

#endif
