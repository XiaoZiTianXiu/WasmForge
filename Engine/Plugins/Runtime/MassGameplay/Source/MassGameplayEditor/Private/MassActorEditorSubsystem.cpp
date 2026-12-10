// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassActorEditorSubsystem.h"
#include "Subsystems/SubsystemCollection.h"
#include "MassActorSubsystem.h"
#include "MassEntityManager.h"
#include "MassEntityEditorSubsystem.h"


//----------------------------------------------------------------------//
//  UMassActorEditorSubsystem
//----------------------------------------------------------------------//

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassActorEditorSubsystem)
void UMassActorEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	UMassEntityEditorSubsystem* MassEditorEditorSubsystem = UMassEntityEditorSubsystem::Get();
	check(MassEditorEditorSubsystem);
	TSharedRef<FMassEntityManager> MassEntityManager = MassEditorEditorSubsystem->GetMutableEntityManager();
	ActorManager = MakeShareable(new FMassActorManager(MassEntityManager));

	Super::Initialize(Collection);
}
