// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintUndoCaptureParticipant.h"

#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Kismet2/KismetEditorUtilities.h"

namespace UE::EditorToolset
{
	bool FBlueprintUndoCaptureParticipant::IsDerivedEditorState(const UObject& Object) const
	{
		return false;
	}

	void FBlueprintUndoCaptureParticipant::PostRollback(TConstArrayView<UObject*> RestoredAssets)
	{
		// A component template is reported as its generated class, so both name the Blueprint.
		TArray<UBlueprint*> Blueprints;
		for (UObject* Asset : RestoredAssets)
		{
			UBlueprint* Blueprint = Cast<UBlueprint>(Asset);
			if (!Blueprint)
			{
				if (const UBlueprintGeneratedClass* GeneratedClass =
					Cast<UBlueprintGeneratedClass>(Asset))
				{
					Blueprint = Cast<UBlueprint>(GeneratedClass->ClassGeneratedBy);
				}
			}
			if (IsValid(Blueprint))
			{
				Blueprints.AddUnique(Blueprint);
			}
		}

		// A collection would free objects a deletion marked as garbage that other pending undo
		// records still revive on restore. Saving would write the rolled-back Blueprint to disk
		// when Save on Compile is enabled.
		const EBlueprintCompileOptions CompileOptions =
			EBlueprintCompileOptions::SkipGarbageCollection | EBlueprintCompileOptions::SkipSave;
		for (UBlueprint* Blueprint : Blueprints)
		{
			FKismetEditorUtilities::CompileBlueprint(Blueprint, CompileOptions);
		}
	}
}
