// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "UObject/NameTypes.h"

struct FDeltaGenPosDataState;
struct FDeltaGenTmlDataTimeline;

struct FDeltaGenVarDataVariantSwitch;

class FDatasmithDeltaGenImportVariantsResult
{
public:
	TArray<FDeltaGenVarDataVariantSwitch> VariantSwitches;
	TSet<FName> SwitchObjects;
	TSet<FName> ToggleObjects;
	TSet<FName> ObjectSetObjects;
};

class FDatasmithDeltaGenImportTmlResult
{
public:
	TArray<FDeltaGenTmlDataTimeline> Timelines;
	TSet<FName> AnimatedObjects;
};

class FDatasmithDeltaGenImportPosResult
{
public:
	TArray<FDeltaGenPosDataState> PosStates;
	TSet<FName> StateObjects;
	TSet<FName> SwitchObjects;
	TSet<FName> SwitchMaterialObjects;
};

class FDatasmithDeltaGenAuxFiles
{
public:
	static FDatasmithDeltaGenImportVariantsResult ParseVarFile(const FString& InFilePath);
	static FDatasmithDeltaGenImportPosResult ParsePosFile(const FString& InFilePath);
	static FDatasmithDeltaGenImportTmlResult ParseTmlFile(const FString& InFilePath);
};


