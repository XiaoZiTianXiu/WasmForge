// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanInstanceFactory.h"

#include "MetaHumanCharacterPaletteEditorAnalytics.h"
#include "MetaHumanCharacterPaletteEditorLog.h"
#include "MetaHumanCollection.h"
#include "MetaHumanInstance.h"

#include "Logging/StructuredLog.h"

#define LOCTEXT_NAMESPACE "MetaHumanInstanceFactory"

UMetaHumanInstanceFactory::UMetaHumanInstanceFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UMetaHumanInstance::StaticClass();
}

UObject* UMetaHumanInstanceFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* Context, FFeedbackContext* Warn)
{
	if (!Collection)
	{
		UE_LOGFMT(LogMetaHumanCharacterPaletteEditor, Error,
			"Can't create MetaHuman Instance {Name}: set the factory's Collection property first",
			InName);
		return nullptr;
	}

	UMetaHumanInstance* NewInstance = NewObject<UMetaHumanInstance>(InParent, InClass, InName, InFlags | RF_Transactional);
	NewInstance->SetMetaHumanCollection(Collection);

	UE::MetaHuman::Analytics::RecordCreateInstanceEvent(Collection, NewInstance);

	return NewInstance;
}

bool UMetaHumanInstanceFactory::ShouldShowInNewMenu() const
{
	// Instances are created from a Collection's context menu, which supplies the required Collection
	return false;
}

FText UMetaHumanInstanceFactory::GetToolTip() const
{
	return LOCTEXT("MetaHumanInstanceFactory_ToolTip", "MetaHuman Instance");
}

#undef LOCTEXT_NAMESPACE
