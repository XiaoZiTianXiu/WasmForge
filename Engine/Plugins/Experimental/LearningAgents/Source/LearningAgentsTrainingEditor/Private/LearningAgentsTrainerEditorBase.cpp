// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LearningAgentsTrainerEditorBase.h"
#include "LearningExternalTrainer.h"
#include "LearningLog.h"
#include "Containers/Ticker.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LearningAgentsTrainerEditorBase)

ALearningAgentsTrainerEditorBase::ALearningAgentsTrainerEditorBase()
{
	LearningAgentsManager = CreateDefaultSubobject<ULearningAgentsManager>(TEXT("LearningAgentsManager"));
}

FLearningAgentsCommunicator ALearningAgentsTrainerEditorBase::MakeFileCommunicator(FDirectoryPath EditorIntermediateRelativePath)
{
	FileTrainer = MakeShared<UE::Learning::FFileTrainer>(UE::Learning::Trainer::GetIntermediatePath(EditorIntermediateRelativePath.Path), ExportFlags);
	FLearningAgentsCommunicator Communicator;
	Communicator.Trainer = FileTrainer;
	return Communicator;
}
