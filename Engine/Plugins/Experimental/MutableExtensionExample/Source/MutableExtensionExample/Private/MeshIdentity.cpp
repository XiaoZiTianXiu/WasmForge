// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshIdentity.h"

#include "MuR/External/MeshAdapter.h"

#define LOCTEXT_NAMESPACE "MutableExtensionExample"


const FText FMeshIdentity::TextInputMesh = LOCTEXT("Mesh", "Mesh");


TArray<TPair<FText, const UScriptStruct*>> FMeshIdentity::GetInputs() const
{
	TArray<TPair<FText, const UScriptStruct*>> Inputs;

	Inputs.Emplace(TextInputMesh, UE::Mutable::FMeshAdapter::StaticStruct());
	
	return Inputs;
}


TPair<FText, const UScriptStruct*> FMeshIdentity::GetOutput() const
{
	return MakeTuple(LOCTEXT("Mesh", "Mesh"), UE::Mutable::FMeshAdapter::StaticStruct());
}


void FMeshIdentity::Evaluate(UE::Mutable::FContext& Context) const
{
	Context.SetOutput(Context.GetInput(TextInputMesh));
}


#undef LOCTEXT_NAMESPACE