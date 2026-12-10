// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanPerformanceFactoryNew.h"
#include "MetaHumanPerformance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanPerformanceFactoryNew)

//////////////////////////////////////////////////////////////////////////
// UMetaHumanPerformanceFactoryNew

#define LOCTEXT_NAMESPACE "MetaHumanPerformanceFactory"

UMetaHumanPerformanceFactoryNew::UMetaHumanPerformanceFactoryNew()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UMetaHumanPerformance::StaticClass();
}

UObject* UMetaHumanPerformanceFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn)
{
	return NewObject<UMetaHumanPerformance>(InParent, InClass, InName, InFlags);
}

FText UMetaHumanPerformanceFactoryNew::GetToolTip() const
{
	return LOCTEXT("MetaHumanPerformanceFactory_ToolTip",
		"MetaHuman Performance Asset\n"
		"\nProduces an Animation Sequence for MetaHuman Control Rig by tracking\n"
		"facial expressions in video - footage from a Capture Source, imported\n"
		"through Capture Manager, using a SkeletalMesh obtained through\n"
		"MetaHuman Identity asset toolkit.");
}

#undef LOCTEXT_NAMESPACE
