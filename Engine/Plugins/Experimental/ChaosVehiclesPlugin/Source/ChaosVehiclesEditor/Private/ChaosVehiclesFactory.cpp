// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosVehiclesFactory.h"
//
//#include "Editor.h"
//#include "Editor/EditorEngine.h"
//#include "Engine/Selection.h"
//
//#define LOCTEXT_NAMESPACE "ChaosVehicles"
//
///////////////////////////////////////////////////////
//// ChaosVehiclesFactory
//
//UChaosVehiclesFactory::UChaosVehiclesFactory(const FObjectInitializer& ObjectInitializer)
//	: Super(ObjectInitializer)
//{
//	bCreateNew = true;
//	bEditAfterNew = true;
//	SupportedClass = UChaosVehicles::StaticClass();
//}
//
//UChaosVehicles* UChaosVehiclesFactory::StaticFactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
//{
//	return static_cast<UChaosVehicles*>(NewObject<UChaosVehicles>(InParent, Class, Name, Flags | RF_Transactional | RF_Public | RF_Standalone));
//}
//
//UObject* UChaosVehiclesFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
//{
//	UChaosVehicles* NewChaosVehicles = StaticFactoryCreateNew(Class, InParent, Name, Flags, Context, Warn);
//	NewChaosVehicles->MarkPackageDirty();
//	return NewChaosVehicles;
//}
//
//#undef LOCTEXT_NAMESPACE
//
//
//
