// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "MetasoundEditorNodeClassTypes.h"
#include "MetasoundFrontendDocument.h"
#include "UObject/ObjectMacros.h"

#include "MetasoundEditorInterfaceTypes.generated.h"

/** How an interface applies to one MetaSound asset class. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundInterfaceClassOptions
{
	GENERATED_BODY()

	/** The asset class path, such as "/Script/MetasoundEngine.MetaSoundSource". */
	UPROPERTY(meta = (PythonReadOnly))
	FString ClassPath;

	/** True when users and scripts can add the interface to an asset of this class, or remove it. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsModifiable = true;

	/** True when new assets of this class get the interface. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsDefault = false;
};

/** A registered MetaSound interface. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundInterfaceInfo
{
	GENERATED_BODY()

	/** The interface name and version. AddInterface takes the name. */
	UPROPERTY(meta = (PythonReadOnly))
	FMetasoundFrontendVersion Version;

	UPROPERTY(meta = (PythonReadOnly))
	FString Description;

	/** Per-class options. A class with no entry can add and remove the interface. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMetaSoundInterfaceClassOptions> UClassOptions;

	/** The graph inputs the interface adds. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMetaSoundNodeClassPin> Inputs;

	/** The graph outputs the interface adds. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMetaSoundNodeClassPin> Outputs;
};
