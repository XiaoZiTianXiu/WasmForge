// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MIR/MIRModule.h"
#include "Materials/MIR/MIRValues.h"
#include "Materials/MIR/MIRTypes.h"
#include "Materials/MIR/MIRInternal.h"
#include "Materials/Material.h"
#include "Materials/MaterialAttributeDefinitionMap.h"
#include "ParameterCollection.h"

#if WITH_EDITOR

namespace MIR
{

FModule::FModule()
: MyUserData{ Allocator }
{
}

FModule::~FModule()
{
	Empty();
}

void FModule::Empty()
{
	Errors.Empty();
	ShadingModelsFromCompilation = {};
	FunctionHLSLs.Empty();
	ParameterCollections.Empty();
	EnvironmentDefines.Empty();
	IntegerEnvironmentDefines.Empty();
	InternedStrings.Empty();
	ParameterIdToData.Empty();
	ParameterInfoToId.Empty();
	Statistics = {};
	MIR::ZeroArray(TArrayView<MIR::FValue*>{ PropertyValues, UE_ARRAY_COUNT(PropertyValues) });
	EntryPoints.Empty();
	Values.Empty();
	CompilationOutput = {};
	CustomOutputs.Empty();
	CustomOutputGroups.Empty();
	SubstrateData = {};
	bUsesVertexPosition = 0;
	bUsesSceneDepth = 0;
	bPotentiallyManipulateTexCoords = 0;
	MyUserData.Empty();
	Allocator.Flush();
}

int32 FModule::AddEntryPoint(FStringView Name, MIR::EStage Stage, int32 NumOutputsHint)
{
	uint32 Index = EntryPoints.Num();

	EntryPoints.Push({
		.Name = InternString(Name),
		.Stage = Stage,
		.RootBlock = {},
	});

	EntryPoints.Last().Outputs.Reserve(NumOutputsHint);

	return Index;
}

void FModule::BeginCustomOutputGroup(FStringView Name, int32 NumOutputs, int32 NumEmittedOutputs)
{
	CustomOutputGroups.Push(FCustomOutputGroup{ Name, NumOutputs, NumEmittedOutputs, CustomOutputs.Num() });
}

FStringView FModule::InternString(FStringView InString)
{
	// Precompute the hash first, to be used in both finding and inserting the string into the set of interned strings
	uint32 KeyHash = GetTypeHash(InString);

	// Look for the string in the set of interned strings first, and return existing if found.
	const FStringView* ExistingString = InternedStrings.FindByHash(KeyHash, InString);
	if (ExistingString)
	{
		return *ExistingString;
	}

	// Allocate the buffer to contain the string
	FStringView::ElementType* String = (FStringView::ElementType*)Allocator.PushBytes(InString.NumBytes() + sizeof(FStringView::ElementType), alignof(FStringView::ElementType));

	// Copy the string over to the interned location
	FMemory::Memcpy(String, InString.GetData(), InString.NumBytes());

	// Mark the null-character at the end
	String[InString.Len()] = 0;

	// Make the view
	FStringView View = { String, InString.Len() };

	// Add the new string into the set of interned strings so future fetches of this string will result in the same unique string
	InternedStrings.AddByHash(KeyHash, View);

	return View;
}

void FModule::AddError(UMaterialExpression* Source, FString Message)
{
	Errors.Push({ Source, MoveTemp(Message) });
}

int32 FModule::FindOrAddParameterCollection(UMaterialParameterCollection* ParameterCollection)
{
	int32 CollectionIndex = ParameterCollections.Find(ParameterCollection);

	if (CollectionIndex == INDEX_NONE)
	{
		if (ParameterCollections.Num() >= MaxNumParameterCollectionsPerMaterial)
		{
			return INDEX_NONE;
		}
		else
		{
			ParameterCollections.Add(ParameterCollection);
			CollectionIndex = ParameterCollections.Num() - 1;
		}
	}

	return CollectionIndex;
}

void FModule::AddFunctionHLSL(const MIR::FFunctionHLSL* Function)
{
	FunctionHLSLs.Add(Function);
}

void FModule::AddIntegerEnvironmentDefine(FName Name, int32 Value)
{
	for (TPair<FName, int32>& Existing : IntegerEnvironmentDefines)
	{
		if (Existing.Key == Name)
		{
			Existing.Value = Value;
			return;
		}
	}
	IntegerEnvironmentDefines.Emplace(Name, Value);
}

void FModule::AddShadingModel(EMaterialShadingModel InShadingModel)
{
	ShadingModelsFromCompilation.AddShadingModel(InShadingModel);
}

bool FModule::IsMaterialPropertyUsed(EMaterialProperty InProperty) const
{
	return PropertyValues[InProperty] && !PropertyValues[InProperty]->EqualsConstant(FMaterialAttributeDefinitionMap::GetDefaultValue(InProperty));
}


} // namespace MIR

#endif // #if WITH_EDITOR
