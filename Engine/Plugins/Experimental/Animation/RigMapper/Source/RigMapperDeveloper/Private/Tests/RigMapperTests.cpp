// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Algo/Reverse.h"
#include "RigMapperDefinition.h"
#include "RigMapper.h"
#include "RigMapperProcessor.h"
#include "Misc/Paths.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "Animation/AnimSequence.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/ScopeExit.h"
#include "Templates/Function.h"
#include "Misc/PackageName.h"


#if WITH_DEV_AUTOMATION_TESTS

DEFINE_LOG_CATEGORY_STATIC(LogRigMapperTest, Verbose, All)

/** FRigMapperProcessor warns about every definition that was not validated, so tests validate what they compile. */
static bool ValidateDefinitions(const TArray<URigMapperDefinition*>& InDefinitions)
{
	bool bAllValid = !InDefinitions.IsEmpty();
	for (URigMapperDefinition* Definition : InDefinitions)
	{
		bAllValid &= Definition && Definition->Validate();
	}
	return bAllValid;
}

/**
 * The test animations exist only in the Beehive project. Checking the package first keeps LoadObject from
 * logging a missing object in every other project.
 */
static UAnimSequence* LoadOptionalTestAnimSequence(const FString& InObjectPath)
{
	if (!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(InObjectPath)))
	{
		return nullptr;
	}
	return LoadObject<UAnimSequence>((UObject*)GetTransientPackage(), *InObjectPath);
}


TArray<URigMapperDefinition*> CreateValidRigMapperDefinitions1()
{
	TArray<URigMapperDefinition*> Definitions;
	Definitions.SetNumUninitialized(2);

	// create the first set of feature definitions, two of each type
	FRigMapperFeatureDefinitions Features1;

	TMap<FString, double> Inputs1;
	Inputs1.Add(FString(TEXT("InputVal1")), 0.25f);
	Inputs1.Add(FString(TEXT("InputVal2")), 0.25f);
	Inputs1.Add(FString(TEXT("InputVal3")), 0.5f);
	FRigMapperWsFeature WSFeature1(FString(TEXT("TestWSFeature1")));
	WSFeature1.Inputs = Inputs1;
	TMap<FString, double> Inputs2;
	Inputs2.Add(FString(TEXT("InputVal4")), 0.4f);
	Inputs2.Add(FString(TEXT("InputVal5")), 0.6f);
	FRigMapperWsFeature WSFeature2(FString(TEXT("TestWSFeature2")));
	WSFeature2.Inputs = Inputs2;
	Features1.WeightedSums.Add(WSFeature1);
	Features1.WeightedSums.Add(WSFeature2);

	FRigMapperMultiplyFeature MultFeature1(FString(TEXT("TestMultFeature1")));
	MultFeature1.Inputs = { FString(TEXT("InputVal1")), FString(TEXT("InputVal2")) };
	FRigMapperMultiplyFeature MultFeature2(FString(TEXT("TestMultFeature2")));
	MultFeature2.Inputs = { FString(TEXT("InputVal2")), FString(TEXT("InputVal3")) };
	Features1.Multiply.Add(MultFeature1);
	Features1.Multiply.Add(MultFeature2);

	FRigMapperSdkFeature SDKFeature1(FString(TEXT("TestSDKFeature1")));
	SDKFeature1.Input = { FString(TEXT("InputVal2")) };
	SDKFeature1.Keys = { { 0, 0 }, { 0.5, 0.6 }, { 1.0, 1.0 } };
	FRigMapperSdkFeature SDKFeature2(FString(TEXT("TestSDKFeature2")));
	SDKFeature2.Input = { FString(TEXT("InputVal5")) };
	SDKFeature2.Keys = { { 0, 0.25 }, { 1, 0.5 } };
	Features1.SDKs.Add(SDKFeature1);
	Features1.SDKs.Add(SDKFeature2);

	Definitions[0] = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (Definitions[0] != nullptr)
	{
		Definitions[0]->Inputs = { FString{ TEXT("InputVal1")}, FString{ TEXT("InputVal2")}, FString{ TEXT("InputVal3")}, FString{ TEXT("InputVal4")}, FString{ TEXT("InputVal5")} };
		Definitions[0]->Features = Features1;
		TMap<FString, FString> Outputs;
		Outputs.Add(FString(TEXT("OutputVal1")), FString(TEXT("TestWSFeature1")));
		Outputs.Add(FString(TEXT("OutputVal2")), FString(TEXT("TestWSFeature2")));
		Outputs.Add(FString(TEXT("OutputVal3")), FString(TEXT("TestMultFeature1")));
		Outputs.Add(FString(TEXT("OutputVal4")), FString(TEXT("TestMultFeature2")));
		Outputs.Add(FString(TEXT("OutputVal5")), FString(TEXT("TestSDKFeature1")));
		Outputs.Add(FString(TEXT("OutputVal6")), FString(TEXT("TestSDKFeature2")));
		Definitions[0]->Outputs = Outputs;
		Definitions[0]->NullOutputs = { FString{ TEXT("OutputVal7")}, FString{ TEXT("OutputVal8")} };
	}

	// create the second set of feature definitions, one of each type
	FRigMapperFeatureDefinitions Features2;

	TMap<FString, double> Inputs3;
	Inputs3.Add(FString(TEXT("OutputVal1")), 0.2f);
	Inputs3.Add(FString(TEXT("OutputVal2")), 0.7f);
	Inputs3.Add(FString(TEXT("OutputVal3")), 0.1f);
	FRigMapperWsFeature WSFeature3(FString(TEXT("TestWSFeature3")));
	WSFeature3.Inputs = Inputs3;
	Features2.WeightedSums.Add(WSFeature3);

	FRigMapperMultiplyFeature MultFeature3(FString(TEXT("TestMultFeature3")));
	MultFeature3.Inputs = { FString(TEXT("OutputVal4")), FString(TEXT("OutputVal5")) };
	Features2.Multiply.Add(MultFeature3);

	FRigMapperSdkFeature SDKFeature3(FString(TEXT("TestSDKFeature3")));
	SDKFeature3.Input = { FString(TEXT("OutputVal6")) };
	SDKFeature3.Keys = { { 0, 0 }, { 1.0, 0.8 } };
	Features2.SDKs.Add(SDKFeature3);

	Definitions[1] = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (Definitions[1] != nullptr)
	{
		Definitions[1]->Inputs = { FString{ TEXT("OutputVal1")}, FString{ TEXT("OutputVal2")}, FString{ TEXT("OutputVal3")},
			FString{ TEXT("OutputVal4")}, FString{ TEXT("OutputVal5")}, FString{ TEXT("OutputVal6")} };
		Definitions[1]->Features = Features2;
		TMap<FString, FString> Outputs;
		Outputs.Add(FString(TEXT("OutputVal9")), FString(TEXT("TestWSFeature3")));
		Outputs.Add(FString(TEXT("OutputVal10")), FString(TEXT("TestMultFeature3")));
		Outputs.Add(FString(TEXT("OutputVal11")), FString(TEXT("TestSDKFeature3")));
		Definitions[1]->Outputs = Outputs;
		Definitions[1]->NullOutputs = { };
	}

	return Definitions;
}

TArray<URigMapperDefinition*> CreateValidRigMapperDefinitions2()
{
	TArray<URigMapperDefinition*> Definitions = CreateValidRigMapperDefinitions1();

	// modify the second definition so it uses an Null Output from the 1st stage
	Definitions[1]->Inputs = { FString{ TEXT("OutputVal1")}, FString{ TEXT("OutputVal2")}, FString{ TEXT("OutputVal3") }, FString{ TEXT("OutputVal8")}, // OutputVal8 is a Null Output from the previous stage
		FString{ TEXT("OutputVal4")}, FString{ TEXT("OutputVal5")}, FString{ TEXT("OutputVal6")} };
	TMap<FString, double> Inputs;
	Inputs.Add(FString(TEXT("OutputVal1")), 0.2f);
	Inputs.Add(FString(TEXT("OutputVal2")), 0.7f);
	Inputs.Add(FString(TEXT("OutputVal8")), 0.1f);
	Definitions[1]->Features.WeightedSums[0].Inputs = Inputs;

	return Definitions;
}

TArray<URigMapperDefinition*> CreateInvalidRigMapperDefinitions1()
{
	TArray<URigMapperDefinition*> Definitions = CreateValidRigMapperDefinitions2();

	// remove the NullOutputs from the first definition which makes the baked combination of the two layers invalid
	Definitions[0]->NullOutputs = {};

	return Definitions;
}

TArray<URigMapperDefinition*> CreateInvalidRigMapperDefinitions2()
{
	TArray<URigMapperDefinition*> Definitions = CreateValidRigMapperDefinitions1();

	// remove one of the inputs for the first definition so it is referenced by a feature but no longer exists
	Definitions[0]->Inputs = { FString{ TEXT("InputVal1")}, FString{ TEXT("InputVal2")}, FString{ TEXT("InputVal3")}, FString{ TEXT("InputVal4")}}; // removed InputVal5

	// in the second definition, add a NullOutput which has the same name as one of the actual outputs
	Definitions[1]->NullOutputs = { FString{ TEXT("OutputVal11")} };

	return Definitions;
}




IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionTest, "RigMapper.RigMapperDefinition", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionTest::RunTest(const FString& InParameters)
{
	UE_LOGF(LogRigMapperTest, Log, "Starting RigMapperDefinitionsTest1: No errors or warnings expected");
	
	TArray<URigMapperDefinition*> Definitions = CreateValidRigMapperDefinitions1();
	URigMapperDefinition* RigMapperDefinition1 = Definitions[0];

	if (!RigMapperDefinition1)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition1 asset");
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Checking validity");

	// check that asset is valid
	if (!RigMapperDefinition1->IsDefinitionValid())
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition1 should be valid");
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Checking validation");
	
	// also check Validate method
	if (!RigMapperDefinition1->Validate())
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition1 should be valid");
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Checking Json Export");

	// test that we can save and re-load the asset from a json string
	FString JsonString1;
	bool bExported = RigMapperDefinition1->ExportAsJsonString(JsonString1);
	if (!bExported)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to export RigMapperDefinition1 asset as a Json String");
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Checking Json import from previous export");
	
	// load back in to a second definition
	URigMapperDefinition* RigMapperDefinition2 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	bool bImported = RigMapperDefinition2->LoadFromJsonString(JsonString1);
	if (!bImported)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to import RigMapperDefinition asset from a Json String");
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Checking Json export from previous import");
	
	FString JsonString2;
	bExported = RigMapperDefinition2->ExportAsJsonString(JsonString2);
	if (!bExported)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to export RigMapperDefinition2 asset as a Json String");
		return false;
	}
	
	// check the same json string and also that functionally correct
	if (JsonString1 != JsonString2)
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition Json export does not give the same result when re-imported");
		return false;
	}

	if (RigMapperDefinition2->Inputs != RigMapperDefinition1->Inputs)
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition Json export does not give the same result when re-imported (Inputs)");
		return false;
	}

	if (RigMapperDefinition2->NullOutputs != RigMapperDefinition1->NullOutputs)
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition Json export does not give the same result when re-imported (NullOutputs)");
		return false;
	}

	TArray<FString> OutputsKeys1, OutputsKeys2;
	RigMapperDefinition1->Outputs.GetKeys(OutputsKeys1);
	RigMapperDefinition2->Outputs.GetKeys(OutputsKeys2);
	if (OutputsKeys1 != OutputsKeys2)
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition Json export does not give the same result when re-imported (Outputs)");
		return false;
	}
	for (int32 Key = 0; Key < OutputsKeys1.Num(); ++Key)
	{
		if (RigMapperDefinition1->Outputs[OutputsKeys1[Key]] != RigMapperDefinition2->Outputs[OutputsKeys1[Key]])
		{
			UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition Json export does not give the same result when re-imported (Outputs)");
			return false;
		}
	}
	
	if (RigMapperDefinition1->Features != RigMapperDefinition2->Features)
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition Json export does not give the same result when re-imported (Features)");
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Checking Json file export");
	
	// repeat the test above but from file
	FString Path = FPaths::ProjectSavedDir() / TEXT("test_export.json");
	bExported = RigMapperDefinition1->ExportAsJsonFile({ Path });
	if (!bExported)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to export RigMapperDefinition1 asset as a Json file");
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Checking Json file export round trip");

	URigMapperDefinition* RigMapperDefinition3 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	bImported = RigMapperDefinition3->LoadFromJsonString(JsonString1);
	if (!bImported)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to import RigMapperDefinition asset from file");
		return false;
	}
	FString JsonString3;
	bExported = RigMapperDefinition3->ExportAsJsonString(JsonString3);
	if (!bExported || JsonString3 != JsonString1 )
	{
		UE_LOGF(LogRigMapperTest, Error, "File-based json export / import of RigMapperDefinition did not work");
		return false;
	}

	// test Empty method
	RigMapperDefinition2->Empty();
	if (!RigMapperDefinition2->Inputs.IsEmpty() || !RigMapperDefinition2->Outputs.IsEmpty() || !RigMapperDefinition2->Features.WeightedSums.IsEmpty() 
		|| !RigMapperDefinition2->Features.SDKs.IsEmpty() || !RigMapperDefinition2->Features.Multiply.IsEmpty()
		|| !RigMapperDefinition2->NullOutputs.IsEmpty())
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition expected to be empty and is not");
		return false;
	}


	UE_LOGF(LogRigMapperTest, Log, "Starting RigMapperDefinitionsTest2: Error(s) and Warning(s) expected");
	
	// construct a couple of invalid definitions and check these are flagged as invalid
	TArray<URigMapperDefinition*> Definitions2 = CreateInvalidRigMapperDefinitions2();
	AddExpectedMessagePlain(TEXT("Undefined input or feature InputVal5 referenced in feature TestWSFeature2"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Undefined input or feature InputVal5 referenced in feature TestSDKFeature2"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Output is also defined as a NullOutput OutputVal11"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1);
	
	if (Definitions2[0]->IsDefinitionValid())
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition should be invalid");
		return false;
	}

	if (Definitions2[1]->IsDefinitionValid())
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition should be invalid");
		return false;
	}

	URigMapperDefinition* DupNameDef = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	DupNameDef->Inputs = { TEXT("In1") };

	FRigMapperWsFeature WS1(TEXT("DupName"));
	WS1.Inputs.Add(TEXT("In1"), 1.0);
	FRigMapperMultiplyFeature Mul1(TEXT("DupName"));   // same name as WS1
	Mul1.Inputs = { TEXT("In1"), TEXT("In1") };

	DupNameDef->Features.WeightedSums.Add(WS1);
	DupNameDef->Features.Multiply.Add(Mul1);

	// An output, so that only the duplicate name is left to report.
	DupNameDef->Outputs = { { TEXT("Out1"), TEXT("DupName") } };
	DupNameDef->NullOutputs = {};

	FRigMapperValidationContext DupContext;
	const bool bIsValid = DupNameDef->IsDefinitionValid(&DupContext, /*bWarn=*/false, /*bForce=*/true);

	// Saved definitions keep their validated state, so duplicates warn rather than fail existing assets.
	if (!bIsValid || DupContext.HasErrors())
	{
		UE_LOGF(LogRigMapperTest, Error, "Duplicate feature names should not fail validation")
		return false;
	}

	const int32 DuplicateWarningCount = DupContext.Messages.FilterByPredicate([](const FRigMapperValidationMessage& Message)
	{
		return Message.Severity == ERigMapperValidationSeverity::Warning
			&& Message.Message.Contains(TEXT("Duplicate feature name: DupName"));
	}).Num();
	if (DuplicateWarningCount != 1)
	{
		UE_LOGF(LogRigMapperTest, Error, "Duplicate feature names should add one warning per name, got %d", DuplicateWarningCount)
		return false;
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperTest, "RigMapper.RigMapper", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

using FRigMapperIndexMap = TArray<int32>;


// the three functions below are adapted from FAnimNode_RigMapper; added here so we can test outside of the anim node

FRigMapperIndexMap MakeIndexMap(const TSharedPtr<FacialRigMapping::FRigMapper>& InOutputRig, const TSharedPtr<FacialRigMapping::FRigMapper>& InInputRig)
{
	const TArray<FName> FromOutputs = InOutputRig->GetOutputNames();
	const TArray<FName> ToInputs =  InInputRig->GetInputNames();

	FRigMapperIndexMap IndexMapping;

	IndexMapping.Reserve(ToInputs.Num());

	for (const FName& Input : ToInputs)
	{
		IndexMapping.Add(FromOutputs.Find(Input));
	}

	return IndexMapping;
}


bool InitializeRigMapping(const TArray<URigMapperDefinition*> & InRigMapperDefinitions, TArray<TSharedPtr<FacialRigMapping::FRigMapper>>& OutRigMappers, 
	TArray<FRigMapperIndexMap>& OutIndexMaps)
{
	OutRigMappers.Empty();
	OutIndexMaps.Empty();

	if (InRigMapperDefinitions.IsEmpty())
	{
		return false;
	}
	for (int32 i = 0; i < InRigMapperDefinitions.Num(); i++)
	{
		if (!InRigMapperDefinitions[i])
		{
			UE_LOGF(LogTemp, Error, "Invalid definition at index %d", i)
			return false;
		}
	}
	OutRigMappers.Empty(InRigMapperDefinitions.Num());
	OutIndexMaps.Empty(InRigMapperDefinitions.Num() - 1);

	for (const URigMapperDefinition* Definition : InRigMapperDefinitions)
	{
		TSharedPtr<FacialRigMapping::FRigMapper> RigMapper = MakeShared<FacialRigMapping::FRigMapper>();

		if (!RigMapper->LoadDefinition(Definition))
		{
			UE_LOGF(LogTemp, Error, "Could not load definition %ls", *Definition->GetPathName())
			OutRigMappers.Empty();
			return false;
		}

		if (OutRigMappers.Num() > 0)
		{
			OutIndexMaps.Add(MakeIndexMap(OutRigMappers.Last(), RigMapper));
		}

		OutRigMappers.Add(RigMapper);
	}

	return true;
}

void EvaluateRigMapping(const TMap<FString, double>& InInputs, const TArray<FRigMapperIndexMap>& InIndexMaps, TArray<TSharedPtr<FacialRigMapping::FRigMapper>>& InOutRigMappers, TMap<FString, double> & OutOutputs)
{
	OutOutputs.Empty();

	for (int32 i = 0; i < InOutRigMappers.Num(); i++)
	{
		const TSharedPtr<FacialRigMapping::FRigMapper> RigMapper = InOutRigMappers[i];
		RigMapper->SetDirty();

		// Set first rig mapper's input values from current pose
		if (i == 0)
		{

			const TArray<FName>& InputNames = RigMapper->GetInputNames();
			for (int32 n = 0; n < InputNames.Num(); n++)
			{
				if (const double* FoundInput = InInputs.Find(InputNames[n].ToString()); FoundInput != nullptr)
				{
					RigMapper->SetDirectValue(n, *FoundInput);
				}
			}
		}
		else
		{
			// Other RigMappers: Link/Map prev rig mapper outputs to current inputs
			check(InIndexMaps.IsValidIndex(i - 1))
			const FRigMapperIndexMap& IndexMapping = InIndexMaps[i - 1];

			// Get output values from previous rig mapper
			TArray<double> PrevOutputValuesInOrder;
			{
				InOutRigMappers[i - 1]->GetOutputValuesInOrder(PrevOutputValuesInOrder);
			}

			// Set input values for current rig mapper
			{
				for (int32 n = 0; n < IndexMapping.Num(); n++)
				{
					if (const int32 Index = IndexMapping[n]; Index != INDEX_NONE)
					{
						RigMapper->SetDirectValue(n, PrevOutputValuesInOrder[Index]);
					}
				}
			}
		}
	}

	// Set outputs from last rig mapper's output values 
	if (!InOutRigMappers.IsEmpty())
	{
		OutOutputs.Empty();
		for (const TPair<FName, double> OutputPair : InOutRigMappers.Last()->GetOutputValues())
		{
			OutOutputs.Add(OutputPair.Key.ToString(), OutputPair.Value);
		}
	}
}

bool FRigMapperTest::RunTest(const FString& InParameters)
{
	TArray<URigMapperDefinition*> RigMapperDefinitions;
	RigMapperDefinitions = CreateValidRigMapperDefinitions1();
	if (RigMapperDefinitions.Num() != 2)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition assets");
		return false;
	}

	TArray<TSharedPtr<FacialRigMapping::FRigMapper>> RigMappers;
	TArray<FRigMapperIndexMap> IndexMaps;

	bool bInitialized = InitializeRigMapping(RigMapperDefinitions, RigMappers, IndexMaps);
	if (!bInitialized)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to initialize RigMapping");
		return false;
	}

	// set up some sample inputs
	TMap<FString, double> Inputs;
	Inputs.Add(FString(TEXT("InputVal1")), 0.25);
	Inputs.Add(FString(TEXT("InputVal2")), 0.4);
	Inputs.Add(FString(TEXT("InputVal3")), 0.5);
	Inputs.Add(FString(TEXT("InputVal4")), 0.6);
	Inputs.Add(FString(TEXT("InputVal5")), 0.75);

	// evaluate the rig mappers; this evaluates the whole thing in the same way in which this is done in the anim node
	TMap<FString, double> Outputs;
	EvaluateRigMapping(Inputs, IndexMaps, RigMappers, Outputs);

	// check that the outputs are correct

	// Inputs
	//	InputVal1 = 0.25
	//	InputVal2 = 0.4
	//	InputVal3 = 0.5
	//	InputVal4 = 0.6
	//	InputVal5 = 0.75
	// 
	// Layer1
	//	TestWSFeature1 = InputVal1 * 0.25 + InputVal2 * 0.25 + InputVal3 * 0.5 = 0.25 * 0.25 + 0.4 * 0.25 + 0.5 * 0.5 = 0.4125
	//	TestWSFeature2 = InputVal4 * 0.4 + InputVal5 * 0.6 = 0.6 * 0.4 + 0.75 * 0.6 = 0.69
	//	TestMultFeature1 = InputVal1 * InputVal2 = 0.25 * 0.4 = 0.1
	//	TestMultFeature2 = InputVal2 * InputVal3 = 0.4 * 0.5 = 0.2
	//	TestSDKFeature1 = InputVal2 SDK values (0,0) (0.5,0.6) (1.0,1.0) = 0.48
	//	TestSDKFeature2 = InputVal5 SDK values (0,0.25) (1,0.5) = 0.4375
	// 
	//	Outputs:
	// 		OutputVal1 = TestWSFeature1 = 0.4125
	//		OutputVal2 = TestWSFeature2 = 0.69
	//		OutputVal3 = TestMultFeature1 = 0.1
	//		OutputVal4 = TestMultFeature2 = 0.2
	//		OutputVal5 = TestSDKFeature1 = 0.48
	//		OutputVal6 = TestSDKFeature2 = 0.4375
	// 
	// Layer2
	//	TestWSFeature3 = OutputVal1 * 0.2 + OutputVal2 * 0.7 + OutputVal3 * 0.1 = 0.4125 * 0.2 + 0.69 * 0.7 + 0.1 * 0.1 = 0.0925
	//	TestMultFeature3 = OutputVal4 * OutputVal5 = 0.096
	//	TestSDKFeature3 = OutputVal6 SDK values (0,0) (1.0, 0.8) = 0.35
	//
	//	Outputs:
	//		OutputVal9 = TestWSFeature3 = 0.5755
	//		OutputVal10 = TestMultFeature3 = 0.096
	//		OutputVal11 = TestSDKFeature3 = 0.35

	const double* OutputVal9 = Outputs.Find(FString(TEXT("OutputVal9")));
	if (!OutputVal9)
	{
		UE_LOGF(LogRigMapperTest, Error, "Could not find Output Value 9 (TestWSFeature3)");
		return false;
	}
	if (!FMath::IsNearlyEqual(*OutputVal9, 0.5755, SMALL_NUMBER))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 9 (TestWSFeature3): %f instead of 0.5755", *OutputVal9);
		return false;
	}
	const double* OutputVal10 = Outputs.Find(FString(TEXT("OutputVal10")));
	if (!OutputVal10)
	{
		UE_LOGF(LogRigMapperTest, Error, "Could not find Output Value 10 (TestMultFeature3)");
		return false;
	}
	if (!FMath::IsNearlyEqual(*OutputVal10, 0.096, SMALL_NUMBER))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 10 (TestMultFeature3): %f instead of 0.096", *OutputVal10);
		return false;
	}
	const double* OutputVal11 = Outputs.Find(FString(TEXT("OutputVal11")));
	if (!OutputVal11)
	{
		UE_LOGF(LogRigMapperTest, Error, "Could not find Output Value 11 (TestSdkFeature3)");
		return false;
	}
	if (!FMath::IsNearlyEqual(*OutputVal11, 0.35, SMALL_NUMBER))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 11 (TestSdkFeature3): %f instead of 0.35", *OutputVal11);
		return false;
	}

	// TODO would also be good to test this in the anim node but beyond the scope of the current tests
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperProcessorTest, "RigMapper.RigMapperProcessor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FRigMapperProcessorTest::RunTest(const FString& InParameters)
{
	const TArray<URigMapperDefinition*> RigMapperDefinitions = CreateValidRigMapperDefinitions1();
	if (RigMapperDefinitions.Num() != 2)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition assets");
		return false;
	}
	if (!ValidateDefinitions(RigMapperDefinitions))
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperDefinition assets failed to validate");
		return false;
	}

	FRigMapperProcessor Processor(RigMapperDefinitions);
	if (!Processor.IsValid())
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to initialize RigMapperProcessor");
		return false;
	}

	// set up some sample inputs
	TArray<FName> InputNames;
	InputNames.Add(TEXT("InputVal1"));
	InputNames.Add(TEXT("InputVal2"));
	InputNames.Add(TEXT("InputVal3"));
	InputNames.Add(TEXT("InputVal4"));
	InputNames.Add(TEXT("InputVal5"));

	FRigMapperProcessor::FPoseValues InputValues;
	InputValues.Add(0.25f);
	InputValues.Add(0.4f);
	InputValues.Add(0.5f);
	InputValues.Add(0.6f);
	InputValues.Add(0.75f);

	// evaluate the rig mappers; this evaluates the whole thing in the same way in which this is done in the anim node
	FRigMapperProcessor::FPoseValues OutputValues;
	if (!Processor.EvaluateFrame(InputNames, InputValues, OutputValues))
	{
		UE_LOGF(LogRigMapperTest, Error, "RigMapperProcessor failed to evaluate input values");
		return false;
	}
	const TArray<FName>& OutputNames = Processor.GetOutputNames();

	// check that the outputs are correct

	// Inputs
	//	InputVal1 = 0.25
	//	InputVal2 = 0.4
	//	InputVal3 = 0.5
	//	InputVal4 = 0.6
	//	InputVal5 = 0.75
	// 
	// Layer1
	//	TestWSFeature1 = InputVal1 * 0.25 + InputVal2 * 0.25 + InputVal3 * 0.5 = 0.25 * 0.25 + 0.4 * 0.25 + 0.5 * 0.5 = 0.4125
	//	TestWSFeature2 = InputVal4 * 0.4 + InputVal5 * 0.6 = 0.6 * 0.4 + 0.75 * 0.6 = 0.69
	//	TestMultFeature1 = InputVal1 * InputVal2 = 0.25 * 0.4 = 0.1
	//	TestMultFeature2 = InputVal2 * InputVal3 = 0.4 * 0.5 = 0.2
	//	TestSDKFeature1 = InputVal2 SDK values (0,0) (0.5,0.6) (1.0,1.0) = 0.48
	//	TestSDKFeature2 = InputVal5 SDK values (0,0.25) (1,0.5) = 0.4375
	// 
	//	Outputs:
	// 		OutputVal1 = TestWSFeature1 = 0.4125
	//		OutputVal2 = TestWSFeature2 = 0.69
	//		OutputVal3 = TestMultFeature1 = 0.1
	//		OutputVal4 = TestMultFeature2 = 0.2
	//		OutputVal5 = TestSDKFeature1 = 0.48
	//		OutputVal6 = TestSDKFeature2 = 0.4375
	// 
	// Layer2
	//	TestWSFeature3 = OutputVal1 * 0.2 + OutputVal2 * 0.7 + OutputVal3 * 0.1 = 0.4125 * 0.2 + 0.69 * 0.7 + 0.1 * 0.1 = 0.0925
	//	TestMultFeature3 = OutputVal4 * OutputVal5 = 0.096
	//	TestSDKFeature3 = OutputVal6 SDK values (0,0) (1.0, 0.8) = 0.35
	//
	//	Outputs:
	//		OutputVal9 = TestWSFeature3 = 0.5755
	//		OutputVal10 = TestMultFeature3 = 0.096
	//		OutputVal11 = TestSDKFeature3 = 0.35

	int32 OutputIndex = OutputNames.Find(FName(TEXT("OutputVal9")));
	if (!OutputValues.IsValidIndex(OutputIndex))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid index for Output Value 9 (TestWSFeature3): %d", OutputIndex);
		return false;
	}
	if (!OutputValues[OutputIndex].IsSet())
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 9 (TestWSFeature3)");
		return false;
	}
	if (!FMath::IsNearlyEqual(OutputValues[OutputIndex].GetValue(), 0.5755, 0.00001))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 9 (TestWSFeature3): %f instead of 0.5755", OutputValues[OutputIndex].GetValue());
		return false;
	}

	OutputIndex = OutputNames.Find(FName(TEXT("OutputVal10")));
	if (!OutputValues.IsValidIndex(OutputIndex))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid index for Output Value 10 (TestMultFeature3): %d", OutputIndex);
		return false;
	}
	if (!OutputValues[OutputIndex].IsSet())
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 10 (TestMultFeature3)");
		return false;
	}
	if (!FMath::IsNearlyEqual(OutputValues[OutputIndex].GetValue(), 0.096, 0.00001))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 10 (TestMultFeature3): %f instead of 0.096", OutputValues[OutputIndex].GetValue());
		return false;
	}

	OutputIndex = OutputNames.Find(FName(TEXT("OutputVal11")));
	if (!OutputValues.IsValidIndex(OutputIndex))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid index for Output Value 11 (TestSdkFeature3): %d", OutputIndex);
		return false;
	}
	if (!OutputValues[OutputIndex].IsSet())
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 11 (TestSdkFeature3)");
		return false;
	}
	if (!FMath::IsNearlyEqual(OutputValues[OutputIndex].GetValue(), 0.35, 0.00001))
	{
		UE_LOGF(LogRigMapperTest, Error, "Invalid value for Output Value 11 (TestSdkFeature3): %f instead of 0.35", OutputValues[OutputIndex].GetValue());
		return false;
	}

	// TODO would also be good to test this in the anim node but beyond the scope of the current tests
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(RigMapperLinkedDefinitionsTest, "RigMapper.RigMapperLinkedDefinitions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool RigMapperLinkedDefinitionsTest::RunTest(const FString& InParameters)
{
	UE_LOGF(LogRigMapperTest, Log, "Starting RigMapperLinkedDefinitionsTest1: No error or warning expected");
	
	// create two rigmapper definitions
	TArray<URigMapperDefinition*> RigMapperDefinitions1 = CreateValidRigMapperDefinitions1();
	if (RigMapperDefinitions1.Num() != 2)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition assets");
		return false;
	}

	// link the definitions and bake
	URigMapperLinkedDefinitions * LinkedDefinitions1 = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions1)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create a RigMapperLinkedDefinitions");
		return false;
	}

	LinkedDefinitions1->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions1)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition");
		return false;
	}

	LinkedDefinitions1->SourceDefinitions = RigMapperDefinitions1;
	bool bBaked = LinkedDefinitions1->BakeDefinitions();

	if (!bBaked)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to bake definitions");
		return false;
	}

	// now evaluate the result of the baked definitions and check that the results are as expected
	TArray<URigMapperDefinition*> BakedRigMapperDefinitions;
	BakedRigMapperDefinitions.SetNumUninitialized(1);
	BakedRigMapperDefinitions[0] = LinkedDefinitions1->BakedDefinition;

	TArray<TSharedPtr<FacialRigMapping::FRigMapper>> RigMappers;
	TArray<FRigMapperIndexMap> IndexMaps;

	bool bInitialized = InitializeRigMapping(BakedRigMapperDefinitions, RigMappers, IndexMaps);
	if (!bInitialized)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to initialize RigMapping");
		return false;
	}

	// set up some sample inputs
	TMap<FString, double> Inputs;
	Inputs.Add(FString(TEXT("InputVal1")), 0.25);
	Inputs.Add(FString(TEXT("InputVal2")), 0.4);
	Inputs.Add(FString(TEXT("InputVal3")), 0.5);
	Inputs.Add(FString(TEXT("InputVal4")), 0.6);
	Inputs.Add(FString(TEXT("InputVal5")), 0.75);

	// evaluate the rig mappers; this evaluates the whole thing in the same way in which this is done in the anim node
	TMap<FString, double> Outputs;
	EvaluateRigMapping(Inputs, IndexMaps, RigMappers, Outputs);


	const double* OutputVal9 = Outputs.Find(FString(TEXT("OutputVal9")));
	const double* OutputVal10 = Outputs.Find(FString(TEXT("OutputVal10")));
	const double* OutputVal11 = Outputs.Find(FString(TEXT("OutputVal11")));

	if (!OutputVal9 || !OutputVal10 || !OutputVal11 || !FMath::IsNearlyEqual(*OutputVal9, 0.5755, SMALL_NUMBER)
		|| !FMath::IsNearlyEqual(*OutputVal10, 0.096, SMALL_NUMBER) || !FMath::IsNearlyEqual(*OutputVal11, 0.35, SMALL_NUMBER))
	{
		UE_LOGF(LogRigMapperTest, Error, "Output values for tested baked rig-mapping are not as expected");
		return false;
	}

	// test other methods
	if (!LinkedDefinitions1->AreLinkedDefinitionsValid())
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions are expected to be valid, and are not");
		return false;
	}

	if (!LinkedDefinitions1->Validate())
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions are expected to be valid, and are not");
		return false;
	}

	// no explicit test for GetBakedInputRec here

	UE_LOGF(LogRigMapperTest, Log, "Starting RigMapperLinkedDefinitionsTest2: One warning expected, validation should still pass");
	
	// test for a case where one of the NullOutputs is used; this should still be valid, but the validation warns
	// that the input will have no value at runtime
	AddExpectedMessagePlain(TEXT("Input OutputVal8 in definition 1 is sourced from a NullOutput in definition 0"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1);
	TArray<URigMapperDefinition*> RigMapperDefinitions2 = CreateValidRigMapperDefinitions2();

	URigMapperLinkedDefinitions* LinkedDefinitions2 = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions2)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create a RigMapperLinkedDefinitions");
		return false;
	}

	LinkedDefinitions2->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions2)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition");
		return false;
	}

	LinkedDefinitions2->SourceDefinitions = RigMapperDefinitions2;
	bBaked = LinkedDefinitions2->BakeDefinitions();

	if (!bBaked)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to bake definitions");
		return false;
	}

	if (!LinkedDefinitions2->AreLinkedDefinitionsValid())
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions are expected to be valid, and are not");
		return false;
	}

	// now test for a couple of invalid cases and check that validation catches these

	UE_LOGF(LogRigMapperTest, Log, "Starting RigMapperLinkedDefinitionsTest3: Warning(s) expected, validation should still pass");

	// case 1 is definitions where the second set has an input that does not match any
	// output or NullOutput of the first set. Under the relaxed validation rules this is
	// allowed (the input will simply have no value at runtime), but a warning is emitted.
	TArray<URigMapperDefinition*> RigMapperDefinitions3 = CreateInvalidRigMapperDefinitions1();

	URigMapperLinkedDefinitions* LinkedDefinitions3 = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions3)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create a RigMapperLinkedDefinitions")
		return false;
	}

	LinkedDefinitions3->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions3->BakedDefinition)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition")
		return false;
	}

	LinkedDefinitions3->SourceDefinitions = RigMapperDefinitions3;

	FRigMapperValidationContext BakeContext3;
	bBaked = LinkedDefinitions3->BakeDefinitions(&BakeContext3);

	if (!bBaked)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to bake definitions 3 (relaxed rules - bake should succeed)")
		return false;
	}

	FRigMapperValidationContext ValidateContext3;
	if (!LinkedDefinitions3->AreLinkedDefinitionsValid(&ValidateContext3))
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions 3 are expected to be valid (with warnings), but validation returned false")
		return false;
	}

	if (!ValidateContext3.HasWarnings())
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions 3 should produce at least one warning about unmatched inputs, but produced none")
		return false;
	}

	if (ValidateContext3.HasErrors())
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions 3 should not produce any errors, but produced %d", ValidateContext3.GetErrorCount())
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Starting RigMapperLinkedDefinitionsTest4: Error(s) expected");

	// case 2 is an example where the individual definitions are invalid (NullOutput shadows a real Output, and a feature references an input that no longer exists in Inputs)
	TArray<URigMapperDefinition*> RigMapperDefinitions4 = CreateInvalidRigMapperDefinitions2();

	URigMapperLinkedDefinitions* LinkedDefinitions4 = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions4)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create a RigMapperLinkedDefinitions")
		return false;
	}

	LinkedDefinitions4->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!LinkedDefinitions4->BakedDefinition)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to create RigMapperDefinition")
		return false;
	}

	LinkedDefinitions4->SourceDefinitions = RigMapperDefinitions4;

	// The runtime logs this whenever the baked definition fails, alongside the context it fills.
	AddExpectedMessagePlain(TEXT("Failed to validate the baked definition"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	FRigMapperValidationContext BakeContext4;
	bBaked = LinkedDefinitions4->BakeDefinitions(&BakeContext4);

	if (bBaked)
	{
		UE_LOGF(LogRigMapperTest, Error, "Successfully baked invalid definitions 4 which is not expected")
		return false;
	}

	FRigMapperValidationContext ValidateContext4;
	if (LinkedDefinitions4->AreLinkedDefinitionsValid(&ValidateContext4))
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions 4 are expected to be invalid, and are actually valid")
		return false;
	}

	if (!ValidateContext4.HasErrors())
	{
		UE_LOGF(LogRigMapperTest, Error, "LinkedDefinitions 4 should produce at least one error, but produced none")
		return false;
	}

	UE_LOGF(LogRigMapperTest, Log, "Starting RigMapperLinkedDefinitionsTest5: NullOutput pass-through should be silent (no warnings, no errors)");

	// Definitions2 specifically uses a NullOutput (OutputVal8) from layer 1 as an input to layer 2. The bake path should silently drop it. No warning, no error.
	TArray<URigMapperDefinition*> RigMapperDefinitions5 = CreateValidRigMapperDefinitions2();

	URigMapperLinkedDefinitions* LinkedDefinitions5 = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	LinkedDefinitions5->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	LinkedDefinitions5->SourceDefinitions = RigMapperDefinitions5;

	FRigMapperValidationContext Context5;
	bBaked = LinkedDefinitions5->BakeDefinitions(&Context5);

	if (!bBaked)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to bake definitions 5 (NullOutput pass-through should succeed)")
			return false;
	}

	if (Context5.HasErrors())
	{
		UE_LOGF(LogRigMapperTest, Error, "NullOutput pass-through produced %d unexpected error(s)", Context5.GetErrorCount())
			return false;
	}

	if (Context5.HasWarnings())
	{
		UE_LOGF(LogRigMapperTest, Error, "NullOutput pass-through produced %d unexpected warning(s) — silent drop expected", Context5.GetWarningCount())
			return false;
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperLinkedDefinitionsMathOpBakeTest, "RigMapper.RigMapperLinkedDefinitionsMathOpBake", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperLinkedDefinitionsMathOpBakeTest::RunTest(const FString& InParameters)
{
	auto MakeMathFeature = [](const FString& Name, ERigMapperMathOperation Operation, const TArray<FRigMapperMathInput>& Inputs)
		{
			FRigMapperMathFeature Feature(Name);
			Feature.Operation = Operation;
			Feature.Inputs = Inputs;
			return Feature;
		};

	// Layer 0 uses order-sensitive operations other than the default Min, including a math op that reads another math op.
	URigMapperDefinition* Layer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Layer0->Inputs = { TEXT("x"), TEXT("y") };
	Layer0->Features.MathOps.Add(MakeMathFeature(TEXT("math:max"), ERigMapperMathOperation::Max,
		{ FRigMapperMathInput(TEXT("x"), 0.0), FRigMapperMathInput(TEXT("y"), 0.0) }));
	Layer0->Features.MathOps.Add(MakeMathFeature(TEXT("math:div"), ERigMapperMathOperation::Divide,
		{ FRigMapperMathInput(TEXT("x"), 0.0), FRigMapperMathInput(TEXT("y"), 0.0) }));
	Layer0->Features.MathOps.Add(MakeMathFeature(TEXT("math:clamp"), ERigMapperMathOperation::Clamp,
		{ FRigMapperMathInput(TEXT("math:max"), 0.0), FRigMapperMathInput(TEXT(""), 0.0), FRigMapperMathInput(TEXT(""), 0.5) }));
	Layer0->Outputs = { { TEXT("m"), TEXT("math:max") }, { TEXT("d"), TEXT("math:div") }, { TEXT("c"), TEXT("math:clamp") } };

	// Layer 1 feeds layer-0 math outputs into another math op, plus pass-through outputs.
	URigMapperDefinition* Layer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Layer1->Inputs = { TEXT("m"), TEXT("d"), TEXT("c") };
	Layer1->Features.MathOps.Add(MakeMathFeature(TEXT("math:lerp"), ERigMapperMathOperation::Lerp,
		{ FRigMapperMathInput(TEXT("m"), 0.0), FRigMapperMathInput(TEXT("d"), 0.0), FRigMapperMathInput(TEXT(""), 0.25) }));
	Layer1->Outputs = { { TEXT("outLerp"), TEXT("math:lerp") }, { TEXT("outClamp"), TEXT("c") }, { TEXT("outDiv"), TEXT("d") } };

	URigMapperLinkedDefinitions* LinkedDefinitions = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	LinkedDefinitions->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	LinkedDefinitions->SourceDefinitions = { Layer0, Layer1 };

	FRigMapperValidationContext BakeContext;
	if (!TestTrue(TEXT("Linked definitions with math ops bake"), LinkedDefinitions->BakeDefinitions(&BakeContext)))
	{
		BakeContext.LogAll();
		return false;
	}
	TestEqual(TEXT("Baked output count"), LinkedDefinitions->BakedDefinition->Outputs.Num(), 3);
	TestEqual(TEXT("Baked math op count"), LinkedDefinitions->BakedDefinition->Features.MathOps.Num(), 4);

	TArray<TSharedPtr<FacialRigMapping::FRigMapper>> ChainedMappers;
	TArray<FRigMapperIndexMap> ChainedIndexMaps;
	TArray<TSharedPtr<FacialRigMapping::FRigMapper>> BakedMappers;
	TArray<FRigMapperIndexMap> BakedIndexMaps;
	if (!TestTrue(TEXT("Chained definitions initialize"), InitializeRigMapping({ Layer0, Layer1 }, ChainedMappers, ChainedIndexMaps)) ||
		!TestTrue(TEXT("Baked definition initializes"), InitializeRigMapping({ LinkedDefinitions->BakedDefinition }, BakedMappers, BakedIndexMaps)))
	{
		return false;
	}

	const TArray<TMap<FString, double>> InputSets = {
		{ { TEXT("x"), 0.2 }, { TEXT("y"), 0.8 } },
		{ { TEXT("x"), 0.9 }, { TEXT("y"), 0.3 } },
		{ { TEXT("x"), -0.4 }, { TEXT("y"), 0.5 } },
	};
	for (const TMap<FString, double>& InputSet : InputSets)
	{
		TMap<FString, double> ChainedOutputs;
		TMap<FString, double> BakedOutputs;
		EvaluateRigMapping(InputSet, ChainedIndexMaps, ChainedMappers, ChainedOutputs);
		EvaluateRigMapping(InputSet, BakedIndexMaps, BakedMappers, BakedOutputs);

		for (const TPair<FString, double>& ChainedOutput : ChainedOutputs)
		{
			const double* BakedValue = BakedOutputs.Find(ChainedOutput.Key);
			const FString What = FString::Printf(TEXT("Baked %s for x=%g y=%g"), *ChainedOutput.Key, InputSet[TEXT("x")], InputSet[TEXT("y")]);
			if (TestNotNull(*What, BakedValue))
			{
				TestEqual(*What, *BakedValue, ChainedOutput.Value, UE_DOUBLE_KINDA_SMALL_NUMBER);
			}
		}
	}

	// A chain whose only output is a constants-only math op reads no input, but the baked definition still needs one.
	{
		URigMapperDefinition* ConstLayer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		// The extra inputs are named like the default baked feature name, which the bake must avoid.
		ConstLayer0->Inputs = { TEXT("x"), TEXT("math:const:0"), TEXT("math:const:1") };
		ConstLayer0->Features.MathOps.Add(MakeMathFeature(TEXT("math:const"), ERigMapperMathOperation::Sum,
			{ FRigMapperMathInput(TEXT(""), 0.25), FRigMapperMathInput(TEXT(""), 0.5) }));
		ConstLayer0->Outputs = { { TEXT("k"), TEXT("math:const") } };
		URigMapperDefinition* ConstLayer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		ConstLayer1->Inputs = { TEXT("k") };
		ConstLayer1->Outputs = { { TEXT("outConst"), TEXT("k") } };

		URigMapperLinkedDefinitions* ConstLinked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		ConstLinked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		ConstLinked->SourceDefinitions = { ConstLayer0, ConstLayer1 };
		FRigMapperValidationContext ConstContext;
		if (!TestTrue(TEXT("A constants-only math chain bakes to a valid definition"), ConstLinked->BakeDefinitions(&ConstContext)))
		{
			ConstContext.LogAll();
			return false;
		}
		TestTrue(TEXT("The constants-only bake keeps the chain's inputs"), ConstLinked->BakedDefinition->Inputs == ConstLayer0->Inputs);
		if (TestEqual(TEXT("The constants-only bake keeps one baked math op"), ConstLinked->BakedDefinition->Features.MathOps.Num(), 1))
		{
			TestFalse(TEXT("The baked feature name avoids the inputs named like it"),
				ConstLayer0->Inputs.Contains(ConstLinked->BakedDefinition->Features.MathOps[0].Name));
		}

		TArray<TSharedPtr<FacialRigMapping::FRigMapper>> ConstMappers;
		TArray<FRigMapperIndexMap> ConstIndexMaps;
		if (TestTrue(TEXT("The constants-only bake initializes"), InitializeRigMapping({ ConstLinked->BakedDefinition }, ConstMappers, ConstIndexMaps)))
		{
			TMap<FString, double> ConstOutputs;
			EvaluateRigMapping({ { TEXT("x"), 0.9 } }, ConstIndexMaps, ConstMappers, ConstOutputs);
			const double* ConstValue = ConstOutputs.Find(TEXT("outConst"));
			if (TestNotNull(TEXT("The constants-only bake evaluates its output"), ConstValue))
			{
				TestEqual(TEXT("The constants-only bake keeps the constant result"), *ConstValue, 0.75, UE_DOUBLE_KINDA_SMALL_NUMBER);
			}
		}
	}

	// Multiply and Divide stop reading operands once their result is zero, so an operand that no lower layer
	// provides must not drop an output whose constant leading operands already reach zero.
	{
		URigMapperDefinition* ZeroLayer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		ZeroLayer0->Inputs = { TEXT("x") };
		ZeroLayer0->Outputs = { { TEXT("kx"), TEXT("x") } };
		URigMapperDefinition* ZeroLayer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		ZeroLayer1->Inputs = { TEXT("kx"), TEXT("unprovided") };
		ZeroLayer1->Features.MathOps.Add(MakeMathFeature(TEXT("math:zeroMul"), ERigMapperMathOperation::Multiply,
			{ FRigMapperMathInput(TEXT(""), 0.0), FRigMapperMathInput(TEXT("unprovided"), 0.0) }));
		ZeroLayer1->Features.MathOps.Add(MakeMathFeature(TEXT("math:zeroDiv"), ERigMapperMathOperation::Divide,
			{ FRigMapperMathInput(TEXT(""), 2.0), FRigMapperMathInput(TEXT(""), 0.0), FRigMapperMathInput(TEXT("unprovided"), 0.0) }));
		ZeroLayer1->Outputs = { { TEXT("outMul"), TEXT("math:zeroMul") }, { TEXT("outDiv"), TEXT("math:zeroDiv") }, { TEXT("outX"), TEXT("kx") } };

		URigMapperLinkedDefinitions* ZeroLinked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		ZeroLinked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		ZeroLinked->SourceDefinitions = { ZeroLayer0, ZeroLayer1 };
		FRigMapperValidationContext ZeroContext;
		if (!TestTrue(TEXT("A chain with never-read unprovided operands bakes"), ZeroLinked->BakeDefinitions(&ZeroContext)))
		{
			ZeroContext.LogAll();
			return false;
		}
		TestTrue(TEXT("The bake keeps a Multiply output whose zero constant hides an unprovided operand"),
			ZeroLinked->BakedDefinition->Outputs.Contains(TEXT("outMul")));
		TestTrue(TEXT("The bake keeps a Divide output whose zero divisor hides an unprovided operand"),
			ZeroLinked->BakedDefinition->Outputs.Contains(TEXT("outDiv")));

		TArray<TSharedPtr<FacialRigMapping::FRigMapper>> ZeroMappers;
		TArray<FRigMapperIndexMap> ZeroIndexMaps;
		if (TestTrue(TEXT("The short-circuit bake initializes"), InitializeRigMapping({ ZeroLinked->BakedDefinition }, ZeroMappers, ZeroIndexMaps)))
		{
			TMap<FString, double> ZeroOutputs;
			EvaluateRigMapping({ { TEXT("x"), 0.6 } }, ZeroIndexMaps, ZeroMappers, ZeroOutputs);
			for (const TCHAR* OutputName : { TEXT("outMul"), TEXT("outDiv") })
			{
				const double* ZeroValue = ZeroOutputs.Find(OutputName);
				if (TestNotNull(FString::Printf(TEXT("The short-circuit bake evaluates %s"), OutputName), ZeroValue))
				{
					TestEqual(FString::Printf(TEXT("The short-circuit bake keeps %s at zero"), OutputName), *ZeroValue, 0.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
				}
			}
		}
	}

	// Two weighted-sum drivers that resolve to the same baked math op must sum their weights.
	{
		URigMapperDefinition* SharedLayer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		SharedLayer0->Inputs = { TEXT("x"), TEXT("y") };
		SharedLayer0->Features.MathOps.Add(MakeMathFeature(TEXT("math:max"), ERigMapperMathOperation::Max,
			{ FRigMapperMathInput(TEXT("x"), 0.0), FRigMapperMathInput(TEXT("y"), 0.0) }));
		SharedLayer0->Outputs = { { TEXT("a"), TEXT("math:max") }, { TEXT("b"), TEXT("math:max") } };
		URigMapperDefinition* SharedLayer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		SharedLayer1->Inputs = { TEXT("a"), TEXT("b") };
		FRigMapperWsFeature SharedSum(TEXT("ws:shared"));
		SharedSum.Inputs.Add(TEXT("a"), 0.25);
		SharedSum.Inputs.Add(TEXT("b"), 0.5);
		SharedLayer1->Features.WeightedSums.Add(SharedSum);
		SharedLayer1->Outputs = { { TEXT("outShared"), TEXT("ws:shared") } };

		URigMapperLinkedDefinitions* SharedLinked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		SharedLinked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		SharedLinked->SourceDefinitions = { SharedLayer0, SharedLayer1 };
		FRigMapperValidationContext SharedContext;
		if (!TestTrue(TEXT("A weighted sum with two drivers sharing a math op bakes"), SharedLinked->BakeDefinitions(&SharedContext)))
		{
			SharedContext.LogAll();
			return false;
		}

		TArray<TSharedPtr<FacialRigMapping::FRigMapper>> SharedMappers;
		TArray<FRigMapperIndexMap> SharedIndexMaps;
		if (TestTrue(TEXT("The shared-driver bake initializes"), InitializeRigMapping({ SharedLinked->BakedDefinition }, SharedMappers, SharedIndexMaps)))
		{
			TMap<FString, double> SharedOutputs;
			EvaluateRigMapping({ { TEXT("x"), 0.2 }, { TEXT("y"), 0.8 } }, SharedIndexMaps, SharedMappers, SharedOutputs);
			const double* SharedValue = SharedOutputs.Find(TEXT("outShared"));
			if (TestNotNull(TEXT("The shared-driver bake evaluates its output"), SharedValue))
			{
				TestEqual(TEXT("The shared-driver bake sums both weights"), *SharedValue, 0.75 * 0.8, UE_DOUBLE_KINDA_SMALL_NUMBER);
			}
		}
	}

	// A math op reading an input named like its default baked name must not bake into a feature that reads itself.
	{
		URigMapperDefinition* NamedLayer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		NamedLayer0->Inputs = { TEXT("x"), TEXT("math:sum:0") };
		NamedLayer0->Features.MathOps.Add(MakeMathFeature(TEXT("math:sum"), ERigMapperMathOperation::Sum,
			{ FRigMapperMathInput(TEXT("x"), 0.0), FRigMapperMathInput(TEXT("math:sum:0"), 0.0) }));
		NamedLayer0->Outputs = { { TEXT("s"), TEXT("math:sum") } };
		URigMapperDefinition* NamedLayer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		NamedLayer1->Inputs = { TEXT("s") };
		NamedLayer1->Outputs = { { TEXT("outSum"), TEXT("s") } };

		URigMapperLinkedDefinitions* NamedLinked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		NamedLinked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		NamedLinked->SourceDefinitions = { NamedLayer0, NamedLayer1 };
		FRigMapperValidationContext NamedContext;
		if (!TestTrue(TEXT("A math op reading an input named like its baked name bakes"), NamedLinked->BakeDefinitions(&NamedContext)))
		{
			NamedContext.LogAll();
			return false;
		}
		TestTrue(TEXT("The bake keeps the input named like the baked feature"), NamedLinked->BakedDefinition->Inputs.Contains(TEXT("math:sum:0")));

		TArray<TSharedPtr<FacialRigMapping::FRigMapper>> NamedMappers;
		TArray<FRigMapperIndexMap> NamedIndexMaps;
		if (TestTrue(TEXT("The renamed bake initializes"), InitializeRigMapping({ NamedLinked->BakedDefinition }, NamedMappers, NamedIndexMaps)))
		{
			TMap<FString, double> NamedOutputs;
			EvaluateRigMapping({ { TEXT("x"), 0.2 }, { TEXT("math:sum:0"), 0.3 } }, NamedIndexMaps, NamedMappers, NamedOutputs);
			const double* NamedValue = NamedOutputs.Find(TEXT("outSum"));
			if (TestNotNull(TEXT("The renamed bake evaluates its output"), NamedValue))
			{
				TestEqual(TEXT("The renamed bake sums both inputs"), *NamedValue, 0.5, UE_DOUBLE_KINDA_SMALL_NUMBER);
			}
		}
	}

	// Baked weighted sums keep their range, and a bounded nested sum clamps before its weight is applied.
	{
		FRigMapperFeatureRange UnitRange;
		UnitRange.bHasLowerBound = true;
		UnitRange.LowerBound = 0.0;
		UnitRange.bHasUpperBound = true;
		UnitRange.UpperBound = 1.0;

		URigMapperDefinition* RangeLayer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		RangeLayer0->Inputs = { TEXT("x"), TEXT("y") };
		FRigMapperWsFeature InnerSum(TEXT("ws:inner"));
		InnerSum.Inputs.Add(TEXT("x"), 1.0);
		InnerSum.Inputs.Add(TEXT("y"), 1.0);
		InnerSum.Range = UnitRange;
		RangeLayer0->Features.WeightedSums.Add(InnerSum);
		RangeLayer0->Outputs = { { TEXT("a"), TEXT("ws:inner") }, { TEXT("p"), TEXT("x") } };

		URigMapperDefinition* RangeLayer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		RangeLayer1->Inputs = { TEXT("a"), TEXT("p") };
		FRigMapperWsFeature OuterSum(TEXT("ws:outer"));
		OuterSum.Inputs.Add(TEXT("a"), 2.0);
		RangeLayer1->Features.WeightedSums.Add(OuterSum);
		FRigMapperWsFeature CappedSum(TEXT("ws:capped"));
		CappedSum.Inputs.Add(TEXT("p"), 2.0);
		CappedSum.Range = UnitRange;
		RangeLayer1->Features.WeightedSums.Add(CappedSum);
		RangeLayer1->Outputs = { { TEXT("outNested"), TEXT("ws:outer") }, { TEXT("outCapped"), TEXT("ws:capped") } };

		URigMapperLinkedDefinitions* RangeLinked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		RangeLinked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		RangeLinked->SourceDefinitions = { RangeLayer0, RangeLayer1 };
		FRigMapperValidationContext RangeContext;
		if (!TestTrue(TEXT("Bounded weighted sums bake"), RangeLinked->BakeDefinitions(&RangeContext)))
		{
			RangeContext.LogAll();
			return false;
		}

		TArray<TSharedPtr<FacialRigMapping::FRigMapper>> RangeMappers;
		TArray<FRigMapperIndexMap> RangeIndexMaps;
		if (TestTrue(TEXT("The bounded bake initializes"), InitializeRigMapping({ RangeLinked->BakedDefinition }, RangeMappers, RangeIndexMaps)))
		{
			TMap<FString, double> RangeOutputs;
			EvaluateRigMapping({ { TEXT("x"), 0.8 }, { TEXT("y"), 0.6 } }, RangeIndexMaps, RangeMappers, RangeOutputs);
			const double* NestedValue = RangeOutputs.Find(TEXT("outNested"));
			if (TestNotNull(TEXT("The bounded bake evaluates the nested output"), NestedValue))
			{
				TestEqual(TEXT("The nested sum clamps before its weight"), *NestedValue, 2.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
			}
			const double* CappedValue = RangeOutputs.Find(TEXT("outCapped"));
			if (TestNotNull(TEXT("The bounded bake evaluates the capped output"), CappedValue))
			{
				TestEqual(TEXT("The baked sum keeps its range"), *CappedValue, 1.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
			}
		}
	}

	// Each product reuses the previous one twice, so flattening would double its operands at every level.
	{
		URigMapperDefinition* DeepLayer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		DeepLayer0->Inputs = { TEXT("x") };
		FString Previous = TEXT("x");
		for (int32 Level = 0; Level < 24; ++Level)
		{
			FRigMapperMultiplyFeature Product(FString::Printf(TEXT("mult:%d"), Level));
			Product.Inputs = { Previous, Previous };
			DeepLayer0->Features.Multiply.Add(Product);
			Previous = Product.Name;
		}
		DeepLayer0->Outputs = { { TEXT("deep"), Previous }, { TEXT("plain"), TEXT("x") } };

		URigMapperDefinition* DeepLayer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		DeepLayer1->Inputs = { TEXT("deep"), TEXT("plain") };
		DeepLayer1->Outputs = { { TEXT("outDeep"), TEXT("deep") }, { TEXT("outPlain"), TEXT("plain") } };

		URigMapperLinkedDefinitions* DeepLinked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		DeepLinked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		DeepLinked->SourceDefinitions = { DeepLayer0, DeepLayer1 };
		FRigMapperValidationContext DeepContext;
		TestFalse(TEXT("A product too large to flatten fails the bake"), DeepLinked->BakeDefinitions(&DeepContext));
		TestTrue(TEXT("An exponentially flattening product is reported instead of baked"),
			DeepContext.Messages.ContainsByPredicate([](const FRigMapperValidationMessage& InMessage)
			{
				return InMessage.Message.Contains(TEXT("flattens to more than"));
			}));
		// Not a partial bake: a sum reading the product would otherwise bake as if the product were absent.
		TestTrue(TEXT("The failed bake leaves the baked definition unchanged"), DeepLinked->BakedDefinition->Outputs.IsEmpty());
	}

	// A product reusing one wide sum many times has few operands, though each use lists the sum's whole dependency list.
	{
		URigMapperDefinition* WideLayer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		FRigMapperWsFeature WideSum(TEXT("wide"));
		for (int32 Index = 0; Index < 256; ++Index)
		{
			const FString InputName = FString::Printf(TEXT("in%d"), Index);
			WideLayer0->Inputs.Add(InputName);
			WideSum.Inputs.Add(InputName, 1.0);
		}
		WideLayer0->Features.WeightedSums.Add(WideSum);
		FRigMapperMultiplyFeature Reused(TEXT("reused"));
		Reused.Inputs.Init(TEXT("wide"), 256);
		WideLayer0->Features.Multiply.Add(Reused);
		WideLayer0->Outputs = { { TEXT("product"), TEXT("reused") } };

		URigMapperDefinition* WideLayer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		WideLayer1->Inputs = { TEXT("product") };
		WideLayer1->Outputs = { { TEXT("outProduct"), TEXT("product") } };

		URigMapperLinkedDefinitions* WideLinked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		WideLinked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		WideLinked->SourceDefinitions = { WideLayer0, WideLayer1 };
		FRigMapperValidationContext WideContext;
		TestTrue(TEXT("A product with few operands bakes however its dependencies repeat"), WideLinked->BakeDefinitions(&WideContext));
		TestTrue(TEXT("The reused product is baked"), WideLinked->BakedDefinition->Outputs.Contains(TEXT("outProduct")));
	}
	return true;
}

TArray<TMap<FString, double>> GetTestSequenceCurves(UAnimSequence* InTestAnimSequence, FString InControlSubStr)
{
	const FAnimationCurveData& CurveData = InTestAnimSequence->GetDataModel()->GetCurveData();
	bool bFirstCurve = true;
	TArray<float> RefKeyTimes;
	TArray<TMap<FString, double>> CurveDataRigMapperInputs;

	for (const FFloatCurve& Curve : CurveData.FloatCurves)
	{
		const FString CurveNameStr = Curve.GetName().ToString();

		if (CurveNameStr.Contains(InControlSubStr))
		{
			TArray<float> KeyTimes, KeyValues;
			Curve.GetKeys(KeyTimes, KeyValues);

			if (bFirstCurve)
			{
				bFirstCurve = false;
				CurveDataRigMapperInputs.SetNum(KeyTimes.Num());
				RefKeyTimes = KeyTimes; // we just use the keys from the first curve for simplicity so we don't rely on the anim sequence being keyed every frame; we could add all keys here
			}

			for (int32 KeyCount = 0; KeyCount < RefKeyTimes.Num(); ++KeyCount)
			{
				CurveDataRigMapperInputs[KeyCount].Add(CurveNameStr, Curve.Evaluate(RefKeyTimes[KeyCount]));
			}
		}
	}

	return CurveDataRigMapperInputs;
}


IMPLEMENT_COMPLEX_AUTOMATION_TEST(FTestRigMapperTestRawDefinitionsRoundTrip, "RigMapper.RigMapperTestRawDefinitionsRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FTestRigMapperTestRawDefinitionsRoundTrip::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Add("Verify correctness of RM_FNL_FNH and RM_FNH_FNL Rig Mapper Definitions (round trip low->high followed by high->low)");
	OutTestCommands.Add("FN");

	OutBeautifiedNames.Add("Verify correctness of RM_CDL_CDH and RM_CDH_CDL Rig Mapper Definitions (round trip low->high followed by high->low)");
	OutTestCommands.Add("CD");

	OutBeautifiedNames.Add("Verify correctness of RM_MHL_MHH and RM_MHH_MHL Rig Mapper Definitions (round trip low->high followed by high->low)");
	OutTestCommands.Add("MH");

	OutBeautifiedNames.Add("Verify correctness of RM_FNH_FNM and RM_FNM_FNH Rig Mapper Definitions (round trip low->high followed by high->low); note, we have to test this by adding extra low to high and high to low layers for the FN legacy rig");
	OutTestCommands.Add("FNH_FNM");

	// NB no MHH_FNM test as RM_FNM_MHH mapping does not exist
	// NB no CDH_FNM test as RM_FNM_CDH mapping does not exist

}

bool AreMapsEqualWithTolerance(const TMap<FString, double>& InExpectedMap, const TMap<FString, double>& InActualMap, const FString& InIgnoreBelowZeroDiscrepanciesContainsString = TEXT(""),
	const TArray<FString>& InAllowedMissingOutputControls = {}, double Tolerance = KINDA_SMALL_NUMBER)
{
	// Iterate through the first map
	bool bResult = true;

	for (const TPair<FString, double>& ExpectedPair : InExpectedMap)
	{
		// Check if the second map contains the same key
		const double* ValueInActualMap = InActualMap.Find(ExpectedPair.Key);
		if (ValueInActualMap == nullptr)
		{
			// Key not found in the second map
			if (!InAllowedMissingOutputControls.Find(ExpectedPair.Key))
			{
				UE_LOGF(LogRigMapperTest, Error, "Control %ls with value %f not found in actual output", *ExpectedPair.Key, ExpectedPair.Value);
				bResult = false;
			}
			continue;
		}
		// Compare the values for the same key within the tolerance
		else if (!FMath::IsNearlyEqual(ExpectedPair.Value, *ValueInActualMap, Tolerance))
		{
			// if the control name contains InIgnoreBelowZeroDiscrepanciesContainsString and one value is zero and the
			// other is < zero, just flag this as a warning, not an error
			if (!InIgnoreBelowZeroDiscrepanciesContainsString.IsEmpty() && ExpectedPair.Key.Contains(InIgnoreBelowZeroDiscrepanciesContainsString)&&
				((FMath::IsNearlyEqual(ExpectedPair.Value, 0) && *ValueInActualMap < 0) ||
				(FMath::IsNearlyEqual(*ValueInActualMap, 0) && ExpectedPair.Value < 0)))
			{
				UE_LOGF(LogRigMapperTest, Warning, "Control %ls contains different expected and actual values; mote that curves get clamped in range 0-1 by the animation system so this is not a problem.: %f, %f", *ExpectedPair.Key, ExpectedPair.Value, *ValueInActualMap);
			}
			else
			{
				UE_LOGF(LogRigMapperTest, Error, "Control %ls contains different expected and actual values: %f, %f", *ExpectedPair.Key, ExpectedPair.Value, *ValueInActualMap);
				bResult = false;
			}
		}
	}

	for (const TPair<FString, double>& ActualPair : InActualMap)
	{
		// Check if the first map contains the same key
		const double* ValueInExpectedMap = InExpectedMap.Find(ActualPair.Key);
		if (ValueInExpectedMap == nullptr)
		{
			// Key not found in the first map
			UE_LOGF(LogRigMapperTest, Error, "Additional control %ls found in actual output", *ActualPair.Key);
			bResult = false;
		}
	}

	return bResult;
}


bool FTestRigMapperTestRawDefinitionsRoundTrip::RunTest(const FString& InParameters)
{
	bool bResult = true;
	URigMapperDefinition* HighToLowDef = nullptr;
	URigMapperDefinition* LowToHighDef = nullptr;
	UAnimSequence* TestAnimSequence = nullptr;
	FString TestAnimSequencePath;
	FString LowToHighDefPath;
	FString HighToLowDefPath;
	FString ControlSubStr;
	FString CurveIdentifier;

	const double Tolerance = 0.00001; 

	// load in the appropriate Rig Mapper Definitions for the case we are testing
	if (InParameters == "FN")
	{
		LowToHighDefPath = TEXT("/RigMapper/Definitions/Raw/RM_FNL_FNH.RM_FNL_FNH");
		HighToLowDefPath = TEXT("/RigMapper/Definitions/Raw/RM_FNH_FNL.RM_FNH_FNL");
		TestAnimSequencePath = TEXT("/Game/AutomationTestData/RigMapper/AnimSequences/Fortnite_Base_Head_ROM.Fortnite_Base_Head_ROM");
		ControlSubStr = TEXT("_pose");
		CurveIdentifier = TEXT("_pose");
	}
	else if (InParameters == "CD")
	{
		LowToHighDefPath = TEXT("/RigMapper/Definitions/Raw/RM_CDL_CDH.RM_CDL_CDH");
		HighToLowDefPath = TEXT("/RigMapper/Definitions/Raw/RM_CDH_CDL.RM_CDH_CDL");
		TestAnimSequencePath = TEXT("/Game/AutomationTestData/RigMapper/AnimSequences/FACIAL_3L_RIG_ROM.FACIAL_3L_RIG_ROM");
		ControlSubStr = TEXT("CTRL_");
		CurveIdentifier = TEXT("CTRL_expressions");
	}
	else if (InParameters == "MH")
	{
		LowToHighDefPath = TEXT("/RigMapper/Definitions/Raw/RM_MHL_MHH.RM_MHL_MHH");
		HighToLowDefPath = TEXT("/RigMapper/Definitions/Raw/RM_MHH_MHL.RM_MHH_MHL");
		TestAnimSequencePath = TEXT("/Game/AutomationTestData/RigMapper/AnimSequences/AS_Invictus_MH3.AS_Invictus_MH3");
		ControlSubStr = TEXT("CTRL_");
		CurveIdentifier = TEXT("CTRL_expressions");
	}
	else if (InParameters == "FNH_FNM")
	{
		LowToHighDefPath = TEXT("/RigMapper/Definitions/Raw/RM_FNL_FNH.RM_FNL_FNH");
		HighToLowDefPath = TEXT("/RigMapper/Definitions/Raw/RM_FNH_FNL.RM_FNH_FNL");
		TestAnimSequencePath = TEXT("/Game/AutomationTestData/RigMapper/AnimSequences/Fortnite_Base_Head_ROM.Fortnite_Base_Head_ROM");
		ControlSubStr = TEXT("_pose");
		CurveIdentifier = TEXT("_pose");
	}

	// load in the definitions and test sequence
	LowToHighDef = LoadObject<URigMapperDefinition>((UObject*)GetTransientPackage(), *LowToHighDefPath);
	if (!LowToHighDef)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to load asset from path: %ls", *LowToHighDefPath);
		return false;
	}

	HighToLowDef = LoadObject<URigMapperDefinition>((UObject*)GetTransientPackage(), *HighToLowDefPath);

	if (!HighToLowDef)
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to load asset from path: %ls", *HighToLowDefPath);
		return false;
	}

	TestAnimSequence = LoadOptionalTestAnimSequence(TestAnimSequencePath);

	if (TestAnimSequence)
	{
		const FAnimationCurveData& CurveData = TestAnimSequence->GetDataModel()->GetCurveData();
		TArray<TMap<FString, double>> CurveDataRigMapperInputs = GetTestSequenceCurves(TestAnimSequence, ControlSubStr);

		// special cases for FN anim sequence; we need to make sure that opposing poses are not activated at the same time
		TArray< TPair<FString, FString>> OppositePoses = { { TEXT("L_frown_pose"), TEXT("L_smile_pose") }, { TEXT("R_frown_pose"), TEXT("R_smile_pose") }, 
			{ TEXT("R_lower_lip_up_pose"), TEXT("R_lower_lip_down_pose") }, { TEXT("L_lower_lip_up_pose"), TEXT("L_lower_lip_down_pose") },
			{ TEXT("R_upper_lip_lower_pose"), TEXT("R_upper_lip_raiser_pose") }, { TEXT("L_upper_lip_lower_pose"), TEXT("L_upper_lip_raiser_pose") } };
		if (InParameters == "FN" || InParameters == "FNH_FNM")
		{
			for (int32 Frame = 0; Frame < CurveDataRigMapperInputs.Num(); ++Frame)
			{
				for (int32 SpecialCase = 0; SpecialCase < OppositePoses.Num(); ++SpecialCase)
				{
					if (CurveDataRigMapperInputs[Frame].Find(OppositePoses[SpecialCase].Key) && CurveDataRigMapperInputs[Frame].Find(OppositePoses[SpecialCase].Value))
					{
						if (CurveDataRigMapperInputs[Frame][OppositePoses[SpecialCase].Key] > 0 && CurveDataRigMapperInputs[Frame][OppositePoses[SpecialCase].Value] > 0)
						{
							CurveDataRigMapperInputs[Frame][OppositePoses[SpecialCase].Key] = 0; // arbitrarily set the first of the two poses to 0 so no ambiguity
						}
					}
				}
			}
		}


		// run the round-trip test
		TArray<URigMapperDefinition*> RigMapperDefinitions;
		if (InParameters == "FNH_FNM")
		{
			// special case; we need to load in extra layers converting FNH_FNM and back as our anim sequence obviously only
			// uses raw curves
			FString FNH_FNMDefPath = TEXT("/RigMapper/Definitions/Raw/RM_FNH_FNM.RM_FNH_FNM");
			URigMapperDefinition* FNH_FNM = LoadObject<URigMapperDefinition>((UObject*)GetTransientPackage(), *FNH_FNMDefPath);
			if (!FNH_FNM)
			{
				UE_LOGF(LogRigMapperTest, Error, "Failed to load asset from path: %ls", *FNH_FNMDefPath);
				return false;
			}
			FString FNM_FNHDefPath = TEXT("/RigMapper/Definitions/Raw/RM_FNM_FNH.RM_FNM_FNH");
			URigMapperDefinition* FNM_FNH = LoadObject<URigMapperDefinition>((UObject*)GetTransientPackage(), *FNM_FNHDefPath);
			if (!FNM_FNH)
			{
				UE_LOGF(LogRigMapperTest, Error, "Failed to load asset from path: %ls", *FNM_FNHDefPath);
				return false;
			}
			RigMapperDefinitions = { LowToHighDef, FNH_FNM, FNM_FNH, HighToLowDef };
		}
		else
		{
			RigMapperDefinitions = { LowToHighDef, HighToLowDef };
		}
		TArray<TSharedPtr<FacialRigMapping::FRigMapper>> RigMappers;
		TArray<FRigMapperIndexMap> IndexMaps;

		bool bInitialized = InitializeRigMapping(RigMapperDefinitions, RigMappers, IndexMaps);
		if (!bInitialized)
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to initialize RigMapping");
			return false;
		}

		if (CurveDataRigMapperInputs.IsEmpty())
		{
			UE_LOGF(LogRigMapperTest, Error, "Expected test data to contain at least one frame");
			return false;
		}

		for (int32 Frame = 0; Frame < CurveDataRigMapperInputs.Num(); ++Frame)
		{
			// fill in any inputs missing in the anim sequence
			for (int32 Input = 0; Input < LowToHighDef->Inputs.Num(); ++Input)
			{
				if (!CurveDataRigMapperInputs[Frame].Find(LowToHighDef->Inputs[Input]))
				{
					CurveDataRigMapperInputs[Frame].Add(LowToHighDef->Inputs[Input], 0);
					if (Frame == 0)
					{
						UE_LOGF(LogRigMapperTest, Warning, "Missing value in test anim sequence for control: %ls , setting to 0", *LowToHighDef->Inputs[Input]);
					}
				}
			}
		}

		for (int32 Frame = 0; Frame < CurveDataRigMapperInputs.Num(); ++Frame)
		{
			// evaluate the rig mappers; this evaluates the whole thing in the same way in which this is done in the anim node
			TMap<FString, double> Outputs;
			EvaluateRigMapping(CurveDataRigMapperInputs[Frame], IndexMaps, RigMappers, Outputs);

			// check that the round trip gives outputs which are identical to the inputs
			if (!AreMapsEqualWithTolerance(CurveDataRigMapperInputs[Frame], Outputs, CurveIdentifier, {}, Tolerance))
			{
				UE_LOGF(LogRigMapperTest, Error, "Frame %d contains different values for LowToHigh->HighToLow round trip test", Frame);
				bResult = false;
			}
		}
	}
	else
	{
		// skipped, not failed: the test data is only available in the Beehive project
		AddInfo(FString::Printf(TEXT("SKIPPED: test animation sequence %s not found. This test data is only available in project Sandbox/Anim/Beehive."),
			*TestAnimSequencePath));
	}

	return bResult;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FTestRigMapperCompareBakedVsUnbakedPluginDefinitions, "RigMapper.RigMapperCompareBakedVsUnbakedPluginDefinitions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FTestRigMapperCompareBakedVsUnbakedPluginDefinitions::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Add("Verify that baked definition RM_MHL_FNL gives the same result as the stack of individual unbaked definitions");
	OutTestCommands.Add("MHL_FNL");

	OutBeautifiedNames.Add("Verify that baked definition RM_MHL_CDL gives the same result as the stack of individual unbaked definitions");
	OutTestCommands.Add("MHL_CDL");

	OutBeautifiedNames.Add("Verify that baked definition RM_CDL_FNL gives the same result as the stack of individual unbaked definitions");
	OutTestCommands.Add("CDL_FNL");
}

bool FTestRigMapperCompareBakedVsUnbakedPluginDefinitions::RunTest(const FString& InParameters)
{
	bool bResult = true;
	UAnimSequence* TestAnimSequence = nullptr;
	TArray<FString> UnbakedDefinitionPaths;
	FString TestAnimSequencePath;
	FString BakedDefinitionPath;
	const FString ControlSubStr = TEXT("CTRL_");
	const FString CurveIdentifier = TEXT("CTRL_expressions");

	const double Tolerance = 0.00001;

	// load in the appropriate Rig Mapper Definitions for the case we are testing
	if (InParameters == "MHL_FNL")
	{
		BakedDefinitionPath = TEXT("/RigMapper/Definitions/Baked/RM_MHL_FNL.RM_MHL_FNL");
		UnbakedDefinitionPaths = { TEXT("/RigMapper/Definitions/Raw/RM_MHL_MHH.RM_MHL_MHH"),
			TEXT("/RigMapper/Definitions/Raw/RM_MHH_FNM.RM_MHH_FNM"),
			TEXT("/RigMapper/Definitions/Raw/RM_FNM_FNH.RM_FNM_FNH"),
			TEXT("/RigMapper/Definitions/Raw/RM_FNH_FNL.RM_FNH_FNL")
		};
		TestAnimSequencePath = TEXT("/Game/AutomationTestData/RigMapper/AnimSequences/AS_Invictus_MH3.AS_Invictus_MH3");
	}
	else if (InParameters == "MHL_CDL")
	{
		BakedDefinitionPath = TEXT("/RigMapper/Definitions/Baked/RM_MHL_CDL.RM_MHL_CDL");
		UnbakedDefinitionPaths = { TEXT("/RigMapper/Definitions/Raw/RM_MHL_MHH.RM_MHL_MHH"), 
			TEXT("/RigMapper/Definitions/Raw/RM_MHH_CDH.RM_MHH_CDH"),
			TEXT("/RigMapper/Definitions/Raw/RM_CDH_CDL.RM_CDH_CDL")
		};
		TestAnimSequencePath = TEXT("/Game/AutomationTestData/RigMapper/AnimSequences/AS_Invictus_MH3.AS_Invictus_MH3");
	}
	else if (InParameters == "CDL_FNL")
	{
		BakedDefinitionPath = TEXT("/RigMapper/Definitions/Baked/RM_CDL_FNL.RM_CDL_FNL");
		UnbakedDefinitionPaths = { TEXT("/RigMapper/Definitions/Raw/RM_CDL_CDH.RM_CDL_CDH"),
			TEXT("/RigMapper/Definitions/Raw/RM_CDH_FNM.RM_CDH_FNM"),
			TEXT("/RigMapper/Definitions/Raw/RM_FNM_FNL.RM_FNM_FNL"),
		};
		TestAnimSequencePath = TEXT("/Game/AutomationTestData/RigMapper/AnimSequences/FACIAL_3L_RIG_ROM.FACIAL_3L_RIG_ROM");
	}

	// load in the definitions and test sequence
	TArray<TSharedPtr<FacialRigMapping::FRigMapper>> RigMappersUnbaked, RigMappersBaked;
	TArray<URigMapperDefinition*> RigMapperDefinitionsUnbaked, RigMapperDefinitionsBaked;
	RigMapperDefinitionsUnbaked.SetNum(UnbakedDefinitionPaths.Num());
	RigMapperDefinitionsBaked.SetNum(1);
	TArray<FRigMapperIndexMap> IndexMapsUnbaked, IndexMapsBaked;

	RigMapperDefinitionsBaked[0] = LoadObject<URigMapperDefinition>((UObject*)GetTransientPackage(), *BakedDefinitionPath);
	if (!RigMapperDefinitionsBaked[0])
	{
		UE_LOGF(LogRigMapperTest, Error, "Failed to load asset from path: %ls", *BakedDefinitionPath);
		return false;
	}

	for (int32 Def = 0; Def < RigMapperDefinitionsUnbaked.Num(); ++Def)
	{
		RigMapperDefinitionsUnbaked[Def] = LoadObject<URigMapperDefinition>((UObject*)GetTransientPackage(), *UnbakedDefinitionPaths[Def]);
		if (!RigMapperDefinitionsUnbaked[Def])
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to load asset from path: %ls", *UnbakedDefinitionPaths[Def]);
			return false;
		}
	}

	TestAnimSequence = LoadOptionalTestAnimSequence(TestAnimSequencePath);

	if (TestAnimSequence)
	{
		// run the comparison test
		const FAnimationCurveData& CurveData = TestAnimSequence->GetDataModel()->GetCurveData();
		TArray<TMap<FString, double>> CurveDataRigMapperInputs = GetTestSequenceCurves(TestAnimSequence, ControlSubStr);

		bool bInitialized = InitializeRigMapping(RigMapperDefinitionsUnbaked, RigMappersUnbaked, IndexMapsUnbaked);
		if (!bInitialized)
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to initialize unbaked RigMapping");
			return false;
		}

		bInitialized = InitializeRigMapping(RigMapperDefinitionsBaked, RigMappersBaked, IndexMapsBaked);
		if (!bInitialized)
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to initialize baked RigMapping");
			return false;
		}

		if (CurveDataRigMapperInputs.IsEmpty())
		{
			UE_LOGF(LogRigMapperTest, Error, "Expected test data to contain at least one frame");
			return false;
		}

		for (int32 Frame = 0; Frame < CurveDataRigMapperInputs.Num(); ++Frame)
		{
			// fill in any inputs missing in the anim sequence
			for (int32 Input = 0; Input < RigMapperDefinitionsBaked[0]->Inputs.Num(); ++Input)
			{
				if (!CurveDataRigMapperInputs[Frame].Find(RigMapperDefinitionsBaked[0]->Inputs[Input]))
				{
					CurveDataRigMapperInputs[Frame].Add(RigMapperDefinitionsBaked[0]->Inputs[Input], 0);
					if (Frame == 0)
					{
						UE_LOGF(LogRigMapperTest, Warning, "Missing value in test anim sequence for control: %ls , setting to 0", *RigMapperDefinitionsBaked[0]->Inputs[Input]);
					}
				}
			}
		}

		for (int32 Frame = 0; Frame < CurveDataRigMapperInputs.Num(); ++Frame)
		{
			// evaluate the rig mappers for both baked and unbaked cases; this evaluates the whole thing in the same way in which this is done in the anim node
			TMap<FString, double> OutputsBaked, OutputsUnbaked;
			EvaluateRigMapping(CurveDataRigMapperInputs[Frame], IndexMapsBaked, RigMappersBaked, OutputsBaked);
			EvaluateRigMapping(CurveDataRigMapperInputs[Frame], IndexMapsUnbaked, RigMappersUnbaked, OutputsUnbaked);

			// check that the round trip gives outputs which are identical to the inputs
			if (!AreMapsEqualWithTolerance(OutputsUnbaked, OutputsBaked, CurveIdentifier, {}, Tolerance))
			{
				UE_LOGF(LogRigMapperTest, Error, "Frame %d contains different values for unbaked vs. baked definition test", Frame);
				bResult = false;
			}
		}
	}
	else
	{
		// skipped, not failed: the test data is only available in the Beehive project
		AddInfo(FString::Printf(TEXT("SKIPPED: test animation sequence %s not found. This test data is only available in project Sandbox/Anim/Beehive."),
			*TestAnimSequencePath));
	}

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperValidationContextTest, "RigMapper.RigMapperValidationContext", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperValidationContextTest::RunTest(const FString& InParameters)
{
	FRigMapperValidationContext Context;

	// Empty state
	if (Context.HasErrors() || Context.HasWarnings())
	{
		UE_LOGF(LogRigMapperTest, Error, "Newly constructed context should be empty")
		return false;
	}
	if (Context.GetErrorCount() != 0 || Context.GetWarningCount() != 0)
	{
		UE_LOGF(LogRigMapperTest, Error, "Empty context counts should be 0")
		return false;
	}

	// Add warnings and errors
	Context.AddWarning(TEXT("Warning A"));
	Context.AddWarning(TEXT("Warning B"), 2);
	Context.AddError(TEXT("Error A"), 1);

	if (Context.GetWarningCount() != 2 || Context.GetErrorCount() != 1)
	{
		UE_LOGF(LogRigMapperTest, Error, "Expected 2 warnings and 1 error, got %d warnings and %d errors",
			Context.GetWarningCount(), Context.GetErrorCount())
		return false;
	}

	if (!Context.HasWarnings() || !Context.HasErrors())
	{
		UE_LOGF(LogRigMapperTest, Error, "HasWarnings/HasErrors should return true after adding messages")
		return false;
	}

	// Verify message contents and severity/index propagation
	if (Context.Messages.Num() != 3)
	{
		UE_LOGF(LogRigMapperTest, Error, "Expected 3 messages, got %d", Context.Messages.Num())
		return false;
	}

	if (Context.Messages[0].Severity != ERigMapperValidationSeverity::Warning ||
		Context.Messages[0].Message != TEXT("Warning A") ||
		Context.Messages[0].DefinitionIndex != INDEX_NONE)
	{
		UE_LOGF(LogRigMapperTest, Error, "Message[0] (Warning A) was not stored correctly")
		return false;
	}

	if (Context.Messages[1].DefinitionIndex != 2)
	{
		UE_LOGF(LogRigMapperTest, Error, "Message[1] should have DefinitionIndex=2, got %d", Context.Messages[1].DefinitionIndex)
		return false;
	}

	if (Context.Messages[2].Severity != ERigMapperValidationSeverity::Error ||
		Context.Messages[2].DefinitionIndex != 1)
	{
		UE_LOGF(LogRigMapperTest, Error, "Message[2] (Error A) was not stored correctly")
		return false;
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperMathOpTest, "RigMapper.RigMapperMathOp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperMathOpTest::RunTest(const FString& InParameters)
{
	// Helper: builds a single Definition asset containing one MathOp feature with the given operation and inputs (node names or constants). 
	// The definition has three plain inputs "A", "B", "C" available for wiring. The MathOp produces "OutVal".
	auto MakeMathOpDefinition = [](ERigMapperMathOperation Op, const TArray<FRigMapperMathInput>& InMathInputs) -> URigMapperDefinition*
		{
			URigMapperDefinition* Def = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
			if (!Def)
			{
				return nullptr;
			}
			Def->Inputs = { TEXT("A"), TEXT("B"), TEXT("C") };

			FRigMapperMathFeature Feature(TEXT("MathFeature"));
			Feature.Operation = Op;
			Feature.Inputs = InMathInputs;
			Def->Features.MathOps.Add(Feature);

			TMap<FString, FString> Outputs;
			Outputs.Add(TEXT("OutVal"), TEXT("MathFeature"));
			Def->Outputs = Outputs;
			Def->NullOutputs = {};
			return Def;
		};

	auto MakeNodeInput = [](const FString& NodeName) -> FRigMapperMathInput
		{
			FRigMapperMathInput In;
			In.NodeName = NodeName;
			In.ConstantValue = 0.0;
			return In;
		};

	auto MakeConstInput = [](double ConstantValue) -> FRigMapperMathInput
		{
			FRigMapperMathInput In;
			In.NodeName = FString();
			In.ConstantValue = ConstantValue;
			return In;
		};

	// Helper: runs the definition with given input values and returns the output value.
	// Returns false on init/evaluation failure.
	auto EvaluateMathOp = [this](URigMapperDefinition* InDef, const TMap<FString, double>& InInputs, double& OutValue) -> bool
		{
			TArray<URigMapperDefinition*> Definitions = { InDef };
			TArray<TSharedPtr<FacialRigMapping::FRigMapper>> RigMappers;
			TArray<FRigMapperIndexMap> IndexMaps;
			if (!InitializeRigMapping(Definitions, RigMappers, IndexMaps))
			{
				return false;
			}
			TMap<FString, double> Outputs;
			EvaluateRigMapping(InInputs, IndexMaps, RigMappers, Outputs);
			const double* Found = Outputs.Find(TEXT("OutVal"));
			if (!Found)
			{
				return false;
			}
			OutValue = *Found;
			return true;
		};

	struct FCase
	{
		const TCHAR* Name;
		ERigMapperMathOperation Op;
		TArray<FRigMapperMathInput> Inputs;
		TMap<FString, double> InputValues;
		double Expected;
	};

	// Cases for each of the ops. Inputs use node names where possible to exercise the node lookup path;
	// constant inputs are used selectively where they make the test clearer (Clamp/Lerp ranges).
	const TArray<FCase> Cases = {
		// --- Unary ops ---
		{ TEXT("Abs(-0.75)"),       ERigMapperMathOperation::Abs,      { MakeNodeInput(TEXT("A")) },                                          { { TEXT("A"), -0.75 } },                                  0.75 },
		{ TEXT("Negate(0.4)"),      ERigMapperMathOperation::Negate,   { MakeNodeInput(TEXT("A")) },                                          { { TEXT("A"), 0.4 } },                                   -0.4 },
		{ TEXT("Floor(2.7)"),       ERigMapperMathOperation::Floor,    { MakeNodeInput(TEXT("A")) },                                          { { TEXT("A"), 2.7 } },                                    2.0 },
		{ TEXT("Ceil(2.1)"),        ERigMapperMathOperation::Ceil,     { MakeNodeInput(TEXT("A")) },                                          { { TEXT("A"), 2.1 } },                                    3.0 },
		{ TEXT("Round(2.6)"),       ERigMapperMathOperation::Round,    { MakeNodeInput(TEXT("A")) },                                          { { TEXT("A"), 2.6 } },                                    3.0 },

		// --- Binary/N-ary ---
		{ TEXT("Min(0.4, 0.7, 0.2)"),    ERigMapperMathOperation::Min,      { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")), MakeNodeInput(TEXT("C")) }, { { TEXT("A"), 0.4 }, { TEXT("B"), 0.7 }, { TEXT("C"), 0.2 } }, 0.2 },
		{ TEXT("Max(0.4, 0.7, 0.2)"),    ERigMapperMathOperation::Max,      { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")), MakeNodeInput(TEXT("C")) }, { { TEXT("A"), 0.4 }, { TEXT("B"), 0.7 }, { TEXT("C"), 0.2 } }, 0.7 },
		{ TEXT("Sum(0.1, 0.2, 0.3)"),    ERigMapperMathOperation::Sum,      { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")), MakeNodeInput(TEXT("C")) }, { { TEXT("A"), 0.1 }, { TEXT("B"), 0.2 }, { TEXT("C"), 0.3 } }, 0.6 },
		{ TEXT("Average(0.2, 0.4, 0.6)"), ERigMapperMathOperation::Average,  { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")), MakeNodeInput(TEXT("C")) }, { { TEXT("A"), 0.2 }, { TEXT("B"), 0.4 }, { TEXT("C"), 0.6 } }, 0.4 },
		{ TEXT("Multiply(0.5, 0.4)"),     ERigMapperMathOperation::Multiply, { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")) },                                  { { TEXT("A"), 0.5 }, { TEXT("B"), 0.4 } },                          0.2 },
		{ TEXT("Divide(0.6, 0.2)"),       ERigMapperMathOperation::Divide,   { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")) },                                  { { TEXT("A"), 0.6 }, { TEXT("B"), 0.2 } },                          3.0 },

		// --- Ternary ---
		// Clamp(input=1.2, min=0.0, max=1.0) -> 1.0
		{ TEXT("Clamp(1.2, [0, 1])"),     ERigMapperMathOperation::Clamp,    { MakeNodeInput(TEXT("A")), MakeConstInput(0.0), MakeConstInput(1.0) },                  { { TEXT("A"), 1.2 } },                                              1.0 },
		// Clamp(input=-0.3, min=0.0, max=1.0) -> 0.0
		{ TEXT("Clamp(-0.3, [0, 1])"),    ERigMapperMathOperation::Clamp,    { MakeNodeInput(TEXT("A")), MakeConstInput(0.0), MakeConstInput(1.0) },                  { { TEXT("A"), -0.3 } },                                             0.0 },
		// Clamp(input=0.5, min=0.0, max=1.0) -> 0.5 (passthrough)
		{ TEXT("Clamp(0.5, [0, 1])"),     ERigMapperMathOperation::Clamp,    { MakeNodeInput(TEXT("A")), MakeConstInput(0.0), MakeConstInput(1.0) },                  { { TEXT("A"), 0.5 } },                                              0.5 },
		// Lerp(A=0.0, B=1.0, Alpha=0.25) -> 0.25
		{ TEXT("Lerp(0, 1, 0.25)"),       ERigMapperMathOperation::Lerp,     { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")), MakeNodeInput(TEXT("C")) },        { { TEXT("A"), 0.0 }, { TEXT("B"), 1.0 }, { TEXT("C"), 0.25 } },     0.25 },

		// --- Edge cases ---
		// Divide by zero: yields 0.0 per implementation
		{ TEXT("Divide(1.0, 0.0) zero divisor"), ERigMapperMathOperation::Divide, { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")) }, { { TEXT("A"), 1.0 }, { TEXT("B"), 0.0 } }, 0.0 },
		// Multiply with a zero early exits at zero
		{ TEXT("Multiply(0.0, 0.5, 0.9) short circuit"), ERigMapperMathOperation::Multiply, { MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")), MakeNodeInput(TEXT("C")) }, { { TEXT("A"), 0.0 }, { TEXT("B"), 0.5 }, { TEXT("C"), 0.9 } }, 0.0 },
		// Pure constant inputs (no node names), exercises the constant value path
		{ TEXT("Sum(constants only)"),     ERigMapperMathOperation::Sum,      { MakeConstInput(0.1), MakeConstInput(0.2), MakeConstInput(0.3) },                       { /* no node inputs needed */ },                                      0.6 },
	};

	for (const FCase& Case : Cases)
	{
		URigMapperDefinition* Def = MakeMathOpDefinition(Case.Op, Case.Inputs);
		if (!Def)
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to create definition for case '%ls'", Case.Name)
			return false;
		}

		double OutValue = 0.0;
		if (!EvaluateMathOp(Def, Case.InputValues, OutValue))
		{
			UE_LOGF(LogRigMapperTest, Error, "Evaluation failed for case '%ls'", Case.Name)
			return false;
		}

		if (!FMath::IsNearlyEqual(OutValue, Case.Expected, SMALL_NUMBER))
		{
			UE_LOGF(LogRigMapperTest, Error, "Case '%ls' expected %f, got %f", Case.Name, Case.Expected, OutValue)
			return false;
		}
	}

	// --- Failure cases that should NOT evaluate successfully ---

	// --- Validation: IsValid should reject MathOp with too few inputs ---
	{
		URigMapperDefinition* Def = MakeMathOpDefinition(
			ERigMapperMathOperation::Lerp,
			{ MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")) });  // Lerp requires 3

		FRigMapperValidationContext Context;
		const bool bIsValid = Def->IsDefinitionValid(&Context, /*bWarn=*/false, /*bForce=*/true);
		if (bIsValid)
		{
			UE_LOGF(LogRigMapperTest, Error, "Definition with Lerp having only 2 inputs should not be valid")
			return false;
		}
		if (!Context.HasErrors())
		{
			UE_LOGF(LogRigMapperTest, Error, "Lerp with too few inputs should populate errors in the validation context")
			return false;
		}
	}
	// MathOp too many inputs: Abs is unary, giving it 2 inputs should warn but stay valid
	{
		URigMapperDefinition* Def = MakeMathOpDefinition(
			ERigMapperMathOperation::Abs,
			{ MakeNodeInput(TEXT("A")), MakeNodeInput(TEXT("B")) });

		FRigMapperValidationContext Context;
		const bool bIsValid = Def->IsDefinitionValid(&Context, /*bWarn=*/false, /*bForce=*/true);
		if (!bIsValid)
		{
			UE_LOGF(LogRigMapperTest, Error, "Abs with 2 inputs should stay valid (warning, not error)")
				return false;
		}
		if (!Context.HasWarnings() || Context.HasErrors())
		{
			UE_LOGF(LogRigMapperTest, Error, "Abs with 2 inputs should produce exactly a warning (no errors)")
				return false;
		}
	}

	return true;
}

/**
 * Regression coverage for four defects in the batch/caching paths. None of these had any test coverage,
 * which is how all four survived: EvaluateFrames has never been exercised at all, and every existing
 * EvaluateFrame test supplies one fixed curve list and only checks the success path.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperProcessorRegressionTest, "RigMapper.RigMapperProcessorRegression", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperProcessorRegressionTest::RunTest(const FString& InParameters)
{
	const TArray<FName> InputNames = { TEXT("InputVal1"), TEXT("InputVal2"), TEXT("InputVal3"), TEXT("InputVal4"), TEXT("InputVal5") };

	auto MakeInputValues = []()
	{
		FRigMapperProcessor::FPoseValues Values;
		Values.Add(0.25f);
		Values.Add(0.4f);
		Values.Add(0.5f);
		Values.Add(0.6f);
		Values.Add(0.75f);
		return Values;
	};

	/**
	 * EvaluateFrames across a CHAINED pair of definitions.
	 *
	 * The output buffer used to be reset once per rig mapper rather than once per call, so the second
	 * definition wiped the first one's results and then consumed the emptied array as its own input. Every
	 * frame failed and came back empty. Two definitions is the minimum that reproduces it - a single
	 * definition never enters the second iteration.
	 */
	{
		const TArray<URigMapperDefinition*> Definitions = CreateValidRigMapperDefinitions1();
		if (Definitions.Num() != 2)
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to create chained RigMapperDefinition assets");
			return false;
		}
		if (!ValidateDefinitions(Definitions))
		{
			UE_LOGF(LogRigMapperTest, Error, "Chained RigMapperDefinition assets failed to validate");
			return false;
		}

		FRigMapperProcessor Processor(Definitions);
		if (!Processor.IsValid())
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to initialize RigMapperProcessor for the chained pair");
			return false;
		}

		// Three identical frames: the per-frame result must not depend on how many frames were submitted.
		TArray<FRigMapperProcessor::FPoseValues> InFrameValues;
		InFrameValues.Add(MakeInputValues());
		InFrameValues.Add(MakeInputValues());
		InFrameValues.Add(MakeInputValues());

		TArray<FRigMapperProcessor::FPoseValues> OutFrameValues;
		if (!Processor.EvaluateFrames(InputNames, InFrameValues, OutFrameValues))
		{
			UE_LOGF(LogRigMapperTest, Error, "EvaluateFrames failed on a chained definition pair");
			return false;
		}

		if (OutFrameValues.Num() != InFrameValues.Num())
		{
			UE_LOGF(LogRigMapperTest, Error, "EvaluateFrames returned %d frames instead of %d", OutFrameValues.Num(), InFrameValues.Num());
			return false;
		}

		// The precise failure signature of the original bug: output present but empty.
		for (int32 FrameIndex = 0; FrameIndex < OutFrameValues.Num(); FrameIndex++)
		{
			if (OutFrameValues[FrameIndex].IsEmpty())
			{
				UE_LOGF(LogRigMapperTest, Error, "EvaluateFrames produced an empty pose for frame %d of a chained pair", FrameIndex);
				return false;
			}
		}

		/**
		 * Cross-check against the single-frame path, which chains correctly and is already covered by
		 * FRigMapperProcessorTest. Comparing the two is what proves EvaluateFrames produces the right
		 * values, not merely non-empty ones - a fix that returned garbage of the correct length would
		 * pass the emptiness check above.
		 */
		FRigMapperProcessor SingleFrameProcessor(Definitions);
		FRigMapperProcessor::FPoseValues ExpectedValues;
		const FRigMapperProcessor::FPoseValues SingleFrameInput = MakeInputValues();
		if (!SingleFrameProcessor.EvaluateFrame(InputNames, SingleFrameInput, ExpectedValues))
		{
			UE_LOGF(LogRigMapperTest, Error, "EvaluateFrame failed on the chained pair used as the reference result");
			return false;
		}

		for (int32 FrameIndex = 0; FrameIndex < OutFrameValues.Num(); FrameIndex++)
		{
			if (OutFrameValues[FrameIndex].Num() != ExpectedValues.Num())
			{
				UE_LOGF(LogRigMapperTest, Error, "EvaluateFrames frame %d has %d values, EvaluateFrame produced %d",
					FrameIndex, OutFrameValues[FrameIndex].Num(), ExpectedValues.Num());
				return false;
			}

			for (int32 ValueIndex = 0; ValueIndex < ExpectedValues.Num(); ValueIndex++)
			{
				const TOptional<float>& Actual = OutFrameValues[FrameIndex][ValueIndex];
				const TOptional<float>& Expected = ExpectedValues[ValueIndex];

				if (Actual.IsSet() != Expected.IsSet())
				{
					UE_LOGF(LogRigMapperTest, Error, "EvaluateFrames frame %d value %d set-ness disagrees with EvaluateFrame", FrameIndex, ValueIndex);
					return false;
				}

				if (Expected.IsSet() && !FMath::IsNearlyEqual(Actual.GetValue(), Expected.GetValue(), SMALL_NUMBER))
				{
					UE_LOGF(LogRigMapperTest, Error, "EvaluateFrames frame %d value %d is %f, EvaluateFrame produced %f",
						FrameIndex, ValueIndex, Actual.GetValue(), Expected.GetValue());
					return false;
				}
			}
		}
	}

	/**
	 * Index cache invalidation by CONTENT, not count.
	 *
	 * The cache used to be invalidated by comparing its allocated capacity against the curve count, so a
	 * second call with the same NUMBER of curves but different NAMES silently reused the first call's
	 * indices and mapped values onto the wrong inputs - wrong numbers, no error. Reversing the curve list
	 * keeps the count identical and changes every index, so the stale-cache result is provably different
	 * from the correct one.
	 */
	{
		const TArray<URigMapperDefinition*> Definitions = CreateValidRigMapperDefinitions1();
		if (!ValidateDefinitions(Definitions))
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to create valid RigMapperDefinition assets for the index cache test");
			return false;
		}

		// A fresh processor evaluating the reversed list is by definition uncached, so its result is the
		// ground truth the reused processor has to match.
		TArray<FName> ReversedNames = InputNames;
		Algo::Reverse(ReversedNames);

		FRigMapperProcessor::FPoseValues ReversedValues = MakeInputValues();
		Algo::Reverse(ReversedValues);

		FRigMapperProcessor ReferenceProcessor(Definitions);
		FRigMapperProcessor::FPoseValues ExpectedValues;
		if (!ReferenceProcessor.EvaluateFrame(ReversedNames, ReversedValues, ExpectedValues))
		{
			UE_LOGF(LogRigMapperTest, Error, "Reference evaluation of the reversed curve list failed");
			return false;
		}

		// Same processor, two calls: the first populates the cache, the second must invalidate it.
		FRigMapperProcessor ReusedProcessor(Definitions);

		FRigMapperProcessor::FPoseValues FirstCallValues;
		const FRigMapperProcessor::FPoseValues OriginalInput = MakeInputValues();
		if (!ReusedProcessor.EvaluateFrame(InputNames, OriginalInput, FirstCallValues))
		{
			UE_LOGF(LogRigMapperTest, Error, "First evaluation (populating the index cache) failed");
			return false;
		}

		FRigMapperProcessor::FPoseValues SecondCallValues;
		if (!ReusedProcessor.EvaluateFrame(ReversedNames, ReversedValues, SecondCallValues))
		{
			UE_LOGF(LogRigMapperTest, Error, "Second evaluation with a reordered curve list failed");
			return false;
		}

		if (SecondCallValues.Num() != ExpectedValues.Num())
		{
			UE_LOGF(LogRigMapperTest, Error, "Reordered evaluation produced %d values instead of %d", SecondCallValues.Num(), ExpectedValues.Num());
			return false;
		}

		for (int32 ValueIndex = 0; ValueIndex < ExpectedValues.Num(); ValueIndex++)
		{
			const TOptional<float>& Actual = SecondCallValues[ValueIndex];
			const TOptional<float>& Expected = ExpectedValues[ValueIndex];

			if (Actual.IsSet() != Expected.IsSet())
			{
				UE_LOGF(LogRigMapperTest, Error, "Stale index cache: value %d set-ness differs from an uncached evaluation", ValueIndex);
				return false;
			}

			if (Expected.IsSet() && !FMath::IsNearlyEqual(Actual.GetValue(), Expected.GetValue(), SMALL_NUMBER))
			{
				UE_LOGF(LogRigMapperTest, Error, "Stale index cache: value %d is %f but an uncached evaluation gives %f",
					ValueIndex, Actual.GetValue(), Expected.GetValue());
				return false;
			}
		}
	}

	/**
	 * EvaluateFrame must report failure rather than returning true unconditionally. A curve name list
	 * shorter than the value list is rejected by EvaluateFrame_Internal, and that rejection has to reach
	 * the caller.
	 */
	{
		const TArray<URigMapperDefinition*> Definitions = CreateValidRigMapperDefinitions1();
		if (!ValidateDefinitions(Definitions))
		{
			UE_LOGF(LogRigMapperTest, Error, "Failed to create valid RigMapperDefinition assets for the return value test");
			return false;
		}

		FRigMapperProcessor Processor(Definitions);

		TArray<FName> TooFewNames = InputNames;
		TooFewNames.Pop();

		const FRigMapperProcessor::FPoseValues MismatchedValues = MakeInputValues();

		FRigMapperProcessor::FPoseValues OutputValues;
		if (Processor.EvaluateFrame(TooFewNames, MismatchedValues, OutputValues))
		{
			UE_LOGF(LogRigMapperTest, Error, "EvaluateFrame reported success despite a name/value count mismatch");
			return false;
		}
	}

	/** An SDK with no keys must fail cleanly instead of indexing an empty key array. */
	{
		// (UObject*): every other NewObject call in this file casts GetTransientPackage() explicitly.
		// Without it, non-unity builds can't resolve the NewObject<T> overload from a bare UPackage*.
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Definition->Inputs.Add(TEXT("InputVal1"));

		FRigMapperSdkFeature EmptySdk(TEXT("EmptySdk"));
		EmptySdk.Input = TEXT("InputVal1");
		Definition->Features.SDKs.Add(EmptySdk);

		Definition->Outputs.Add(TEXT("OutputVal1"), TEXT("EmptySdk"));

		// Deliberately not validated: the point is that an unvalidated definition with an empty key table
		// is still loadable and must not crash when evaluated. Both warnings are part of that path.
		AddExpectedMessagePlain(TEXT("was not validated"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessagePlain(TEXT("PiecewiseLinear could not calculate the output value"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 1);
		FRigMapperProcessor Processor(Definition);

		const TArray<FName> SdkInputNames = { TEXT("InputVal1") };
		FRigMapperProcessor::FPoseValues SdkInputValues;
		SdkInputValues.Add(0.5f);

		FRigMapperProcessor::FPoseValues OutputValues;

		// The assertion is simply that this returns rather than crashing on Keys[0].
		Processor.EvaluateFrame(SdkInputNames, SdkInputValues, OutputValues);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDependencyCycleTest, "RigMapper.RigMapperDependencyCycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDependencyCycleTest::RunTest(const FString& InParameters)
{
	auto MakeDefinition = [](const FRigMapperFeatureDefinitions& InFeatures, const FString& InOutputSource)
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
		Definition->Inputs = { TEXT("In") };
		Definition->Features = InFeatures;
		Definition->Outputs.Add(TEXT("Out"), InOutputSource);
		return Definition;
	};

	auto HasCycleError = [](const FRigMapperValidationContext& InContext)
	{
		return InContext.Messages.ContainsByPredicate([](const FRigMapperValidationMessage& InMessage)
		{
			return InMessage.Severity == ERigMapperValidationSeverity::Error && InMessage.Message.Contains(TEXT("dependency cycle"));
		});
	};

	// Evaluation recursed through feature links without a guard, so any of these overflowed the stack.
	{
		FRigMapperFeatureDefinitions Features;
		FRigMapperWsFeature Self(TEXT("Self"));
		Self.Inputs.Add(TEXT("In"), 1.0);
		Self.Inputs.Add(TEXT("Self"), 1.0);
		Features.WeightedSums.Add(Self);

		TArray<FString> Cycle;
		TestTrue(TEXT("Self-reference is a cycle"), Features.FindDependencyCycle(Cycle));
		TestEqual(TEXT("Self-reference cycle path"), FString::Join(Cycle, TEXT(" -> ")), FString(TEXT("Self -> Self")));
	}
	{
		// Two-node loop across feature types, closed through a differently cased name: the evaluator
		// resolves names as FNames, so 'wsloop' is the same node as 'WsLoop'.
		FRigMapperFeatureDefinitions Features;
		FRigMapperWsFeature Ws(TEXT("WsLoop"));
		Ws.Inputs.Add(TEXT("In"), 1.0);
		Ws.Inputs.Add(TEXT("MulLoop"), 1.0);
		Features.WeightedSums.Add(Ws);
		FRigMapperMultiplyFeature Mul(TEXT("MulLoop"));
		Mul.Inputs = { TEXT("In"), TEXT("wsloop") };
		Features.Multiply.Add(Mul);

		TArray<FString> Cycle;
		TestTrue(TEXT("Two-node loop is a cycle"), Features.FindDependencyCycle(Cycle));
		TestEqual(TEXT("Two-node cycle closes on its start"), Cycle.Num(), 3);

		URigMapperDefinition* Definition = MakeDefinition(Features, TEXT("WsLoop"));
		FRigMapperValidationContext Context;
		TestFalse(TEXT("Cyclic definition is invalid"), Definition->IsDefinitionValid(&Context, false, true));
		TestTrue(TEXT("Validation names the cycle"), HasCycleError(Context));

		AddExpectedErrorPlain(TEXT("features form a dependency cycle"), EAutomationExpectedErrorFlags::Contains, 1);
		FacialRigMapping::FRigMapper Mapper;
		TestFalse(TEXT("Runtime refuses to load a cyclic definition"), Mapper.LoadDefinition(Definition));
	}
	{
		// A diamond shares a dependency without looping and must stay valid.
		FRigMapperFeatureDefinitions Features;
		FRigMapperSdkFeature Left(TEXT("Left"));
		Left.Input = TEXT("In");
		Left.Keys = { FRigMapperSdkKey(0.0, 0.0), FRigMapperSdkKey(1.0, 1.0) };
		Features.SDKs.Add(Left);
		FRigMapperSdkFeature Right(TEXT("Right"));
		Right.Input = TEXT("In");
		Right.Keys = { FRigMapperSdkKey(0.0, 0.0), FRigMapperSdkKey(1.0, 2.0) };
		Features.SDKs.Add(Right);
		FRigMapperWsFeature Join(TEXT("Join"));
		Join.Inputs.Add(TEXT("Left"), 0.5);
		Join.Inputs.Add(TEXT("Right"), 0.5);
		Features.WeightedSums.Add(Join);

		TArray<FString> Cycle;
		TestFalse(TEXT("Diamond is not a cycle"), Features.FindDependencyCycle(Cycle));
		TestTrue(TEXT("No cycle path for a diamond"), Cycle.IsEmpty());

		URigMapperDefinition* Definition = MakeDefinition(Features, TEXT("Join"));
		FRigMapperValidationContext Context;
		TestTrue(TEXT("Diamond definition is valid"), Definition->IsDefinitionValid(&Context, false, true));
		FacialRigMapping::FRigMapper Mapper;
		TestTrue(TEXT("Diamond definition loads"), Mapper.LoadDefinition(Definition));
	}
	{
		// Clamp evaluates only its first three operands, so a link in an ignored fourth operand cannot loop.
		FRigMapperFeatureDefinitions Features;
		FRigMapperMathFeature Clamp(TEXT("Clamp"));
		Clamp.Operation = ERigMapperMathOperation::Clamp;
		Clamp.Inputs = { FRigMapperMathInput(TEXT("In"), 0.0), FRigMapperMathInput(TEXT(""), 0.0),
			FRigMapperMathInput(TEXT(""), 1.0), FRigMapperMathInput(TEXT("Sum"), 0.0) };
		Features.MathOps.Add(Clamp);
		FRigMapperWsFeature Sum(TEXT("Sum"));
		Sum.Inputs.Add(TEXT("Clamp"), 1.0);
		Features.WeightedSums.Add(Sum);

		TArray<FString> Cycle;
		TestFalse(TEXT("A link in an ignored MathOp operand is not a cycle"), Features.FindDependencyCycle(Cycle));

		URigMapperDefinition* Definition = MakeDefinition(Features, TEXT("Sum"));
		FRigMapperValidationContext Context;
		TestTrue(TEXT("Definition with an ignored cyclic operand is valid"), Definition->IsDefinitionValid(&Context, false, true));
		TestFalse(TEXT("Validation reports no cycle for an ignored operand"), HasCycleError(Context));
		FacialRigMapping::FRigMapper Mapper;
		TestTrue(TEXT("Definition with an ignored cyclic operand loads"), Mapper.LoadDefinition(Definition));

		// The same link in an evaluated operand is still a cycle.
		Features.MathOps[0].Inputs[1].NodeName = TEXT("Sum");
		TestTrue(TEXT("A link in an evaluated MathOp operand is a cycle"), Features.FindDependencyCycle(Cycle));
	}
	{
		// Abs reads only its first operand, so a self-reference in an ignored second operand cannot recurse either.
		FRigMapperFeatureDefinitions Features;
		FRigMapperMathFeature Abs(TEXT("Abs"));
		Abs.Operation = ERigMapperMathOperation::Abs;
		Abs.Inputs = { FRigMapperMathInput(TEXT("In"), 0.0), FRigMapperMathInput(TEXT("Abs"), 0.0) };
		Features.MathOps.Add(Abs);

		URigMapperDefinition* Definition = MakeDefinition(Features, TEXT("Abs"));
		FRigMapperValidationContext Context;
		TestTrue(TEXT("A self-reference in an ignored MathOp operand is valid"), Definition->IsDefinitionValid(&Context, false, true));
		FString Json;
		if (TestTrue(TEXT("A definition with an ignored self-reference exports"), Definition->ExportAsJsonString(Json)))
		{
			URigMapperDefinition* Loaded = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
			AddExpectedMessagePlain(TEXT("Extra inputs will be ignored"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A definition with an ignored self-reference loads from JSON"), Loaded->LoadFromJsonString(Json));
		}

		// The same self-reference in the evaluated operand is still refused.
		Definition->Features.MathOps[0].Inputs[0].NodeName = TEXT("Abs");
		FRigMapperValidationContext SelfContext;
		TestFalse(TEXT("A self-reference in an evaluated MathOp operand is invalid"), Definition->IsDefinitionValid(&SelfContext, false, true));
	}
	{
		// Multiply stops once its running result is zero, so a link after a zero constant cannot loop.
		FRigMapperFeatureDefinitions Features;
		FRigMapperMathFeature Multiply(TEXT("Multiply"));
		Multiply.Operation = ERigMapperMathOperation::Multiply;
		Multiply.Inputs = { FRigMapperMathInput(TEXT(""), 0.0), FRigMapperMathInput(TEXT("Sum"), 0.0) };
		Features.MathOps.Add(Multiply);
		FRigMapperWsFeature Sum(TEXT("Sum"));
		Sum.Inputs.Add(TEXT("In"), 1.0);
		Sum.Inputs.Add(TEXT("Multiply"), 1.0);
		Features.WeightedSums.Add(Sum);

		TArray<FString> Cycle;
		TestFalse(TEXT("A link behind a zero Multiply prefix is not a cycle"), Features.FindDependencyCycle(Cycle));

		URigMapperDefinition* Definition = MakeDefinition(Features, TEXT("Sum"));
		FRigMapperValidationContext Context;
		TestTrue(TEXT("Definition with a link behind a zero Multiply prefix is valid"), Definition->IsDefinitionValid(&Context, false, true));
		FacialRigMapping::FRigMapper Mapper;
		TestTrue(TEXT("Definition with a link behind a zero Multiply prefix loads"), Mapper.LoadDefinition(Definition));

		// A nonzero prefix reads the link, so it is a cycle again.
		Features.MathOps[0].Inputs[0].ConstantValue = 1.0;
		TestTrue(TEXT("A link behind a nonzero Multiply prefix is a cycle"), Features.FindDependencyCycle(Cycle));
	}

	// Bakes Layer0 into a second layer that passes Mid through to Out, then evaluates Out for In.
	const auto BakeAndEvaluate = [this](URigMapperDefinition* InLayer0, const TCHAR* InWhat, double InValue, double& OutValue)
	{
		URigMapperDefinition* Layer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Layer1->Inputs = { TEXT("Mid") };
		FRigMapperWsFeature Pass(TEXT("Pass"));
		Pass.Inputs.Add(TEXT("Mid"), 1.0);
		Layer1->Features.WeightedSums.Add(Pass);
		Layer1->Outputs = { { TEXT("Out"), TEXT("Pass") } };
		URigMapperLinkedDefinitions* Linked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Linked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Linked->SourceDefinitions = { InLayer0, Layer1 };
		FRigMapperValidationContext Context;
		if (!TestTrue(*FString::Printf(TEXT("%s bakes"), InWhat), Linked->BakeDefinitions(&Context)))
		{
			Context.LogAll();
			return false;
		}
		TArray<TSharedPtr<FacialRigMapping::FRigMapper>> Mappers;
		TArray<FRigMapperIndexMap> IndexMaps;
		if (!TestTrue(*FString::Printf(TEXT("%s: the bake initializes"), InWhat), InitializeRigMapping({ Linked->BakedDefinition }, Mappers, IndexMaps)))
		{
			return false;
		}
		TMap<FString, double> Outputs;
		EvaluateRigMapping({ { TEXT("In"), InValue } }, IndexMaps, Mappers, Outputs);
		const double* Value = Outputs.Find(TEXT("Out"));
		if (!TestNotNull(*FString::Printf(TEXT("%s: the bake evaluates Out"), InWhat), Value))
		{
			return false;
		}
		OutValue = *Value;
		return true;
	};
	{
		// The runtime evaluates the last of two same-named features, so the bake must follow that one. The shadowed
		// one reads Y, which reads X: a bake following the shadowed X would recurse until the stack overflows.
		URigMapperDefinition* Layer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Layer0->Inputs = { TEXT("In") };
		FRigMapperWsFeature Shadowed(TEXT("X"));
		Shadowed.Inputs.Add(TEXT("Y"), 1.0);
		FRigMapperWsFeature Evaluated(TEXT("X"));
		Evaluated.Inputs.Add(TEXT("In"), 2.0);
		FRigMapperWsFeature Y(TEXT("Y"));
		Y.Inputs.Add(TEXT("X"), 1.0);
		Layer0->Features.WeightedSums = { Shadowed, Evaluated, Y };
		Layer0->Outputs = { { TEXT("Mid"), TEXT("Y") } };
		double Value = 0.0;
		if (BakeAndEvaluate(Layer0, TEXT("A layer with a shadowed self-reading feature"), 0.25, Value))
		{
			TestEqual(TEXT("The bake follows the evaluated feature"), Value, 0.5, UE_DOUBLE_KINDA_SMALL_NUMBER);
		}
	}
	{
		// Each feature reads the previous two, so the number of paths to In grows exponentially with depth; the bake
		// must visit each feature once rather than once per path.
		URigMapperDefinition* Layer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Layer0->Inputs = { TEXT("In") };
		constexpr int32 Depth = 40;
		for (int32 Index = 0; Index < Depth; ++Index)
		{
			FRigMapperWsFeature Feature(FString::Printf(TEXT("F%d"), Index));
			if (Index == 0)
			{
				Feature.Inputs.Add(TEXT("In"), 1.0);
			}
			else if (Index == 1)
			{
				Feature.Inputs.Add(TEXT("F0"), 1.0);
			}
			else
			{
				Feature.Inputs.Add(FString::Printf(TEXT("F%d"), Index - 1), 0.5);
				Feature.Inputs.Add(FString::Printf(TEXT("F%d"), Index - 2), 0.5);
			}
			Layer0->Features.WeightedSums.Add(Feature);
		}
		Layer0->Outputs = { { TEXT("Mid"), FString::Printf(TEXT("F%d"), Depth - 1) } };
		double Value = 0.0;
		if (BakeAndEvaluate(Layer0, TEXT("A layer with shared dependencies"), 0.25, Value))
		{
			TestEqual(TEXT("The shared-dependency bake evaluates the chain"), Value, 0.25, UE_DOUBLE_KINDA_SMALL_NUMBER);
		}
	}
	{
		// Script can repair a rejected definition's properties directly; validating it must advance the revision so
		// an anim node that failed on the old content retries.
		FRigMapperFeatureDefinitions Features;
		FRigMapperWsFeature Loop(TEXT("Loop"));
		Loop.Inputs.Add(TEXT("Loop"), 1.0);
		Features.WeightedSums.Add(Loop);
		URigMapperDefinition* Definition = MakeDefinition(Features, TEXT("Loop"));
		FRigMapperValidationContext RejectContext;
		TestFalse(TEXT("The self-reading definition fails validation"), Definition->Validate(&RejectContext));
		const uint32 RevisionWhenRejected = Definition->GetCacheRevision();
		Definition->Features.WeightedSums[0].Inputs.Reset();
		Definition->Features.WeightedSums[0].Inputs.Add(TEXT("In"), 1.0);
		FRigMapperValidationContext RepairContext;
		TestTrue(TEXT("The repaired definition validates"), Definition->Validate(&RepairContext));
		TestNotEqual(TEXT("Validating the repair advances the revision"), Definition->GetCacheRevision(), RevisionWhenRejected);
		// An edit that keeps it valid must advance it too, though the validated state does not change.
		const uint32 RevisionBeforeValidEdit = Definition->GetCacheRevision();
		Definition->Features.WeightedSums[0].Inputs[TEXT("In")] = 0.5;
		FRigMapperValidationContext ValidEditContext;
		TestTrue(TEXT("The edited definition stays valid"), Definition->Validate(&ValidEditContext));
		TestNotEqual(TEXT("Validating a valid edit advances the revision"), Definition->GetCacheRevision(), RevisionBeforeValidEdit);
		// Validating unchanged content must not, or every Validate call would rebuild the nodes using it.
		const uint32 RevisionAfterValidEdit = Definition->GetCacheRevision();
		FRigMapperValidationContext UnchangedContext;
		TestTrue(TEXT("The unchanged definition stays valid"), Definition->Validate(&UnchangedContext));
		TestEqual(TEXT("Validating unchanged content keeps the revision"), Definition->GetCacheRevision(), RevisionAfterValidEdit);
		// Edited directly and compiled with no cache clear, then edited back: the cached mapping is the other content's.
		Definition->Features.WeightedSums[0].Inputs[TEXT("In")] = 0.25;
		const FRigMapperProcessor Compiled(Definition);
		TestTrue(TEXT("The directly edited definition compiles"), Compiled.IsValid());
		Definition->Features.WeightedSums[0].Inputs[TEXT("In")] = 0.5;
		const uint32 RevisionBeforeCompiledEditBack = Definition->GetCacheRevision();
		FRigMapperValidationContext CompiledEditBackContext;
		TestTrue(TEXT("The definition edited back after a compile stays valid"), Definition->Validate(&CompiledEditBackContext));
		TestNotEqual(TEXT("Validating content edited back after a compile advances the revision"),
			Definition->GetCacheRevision(), RevisionBeforeCompiledEditBack);
		// Compiled from the validated content: validating it again must not make the nodes using it rebuild.
		const FRigMapperProcessor Recompiled(Definition);
		TestTrue(TEXT("The validated definition compiles"), Recompiled.IsValid());
		const uint32 RevisionAfterRecompile = Definition->GetCacheRevision();
		FRigMapperValidationContext RecompiledContext;
		TestTrue(TEXT("The recompiled definition stays valid"), Definition->Validate(&RecompiledContext));
		TestEqual(TEXT("Validating the content just compiled keeps the revision"), Definition->GetCacheRevision(), RevisionAfterRecompile);
		// Changed and recompiled in between, as after a JSON reload, then edited back: the cached mapping is the other
		// content's, so validating the matching content must advance the revision all the same.
		Definition->Features.WeightedSums[0].Inputs[TEXT("In")] = 0.25;
		Definition->InvalidateCache();
		Definition->Features.WeightedSums[0].Inputs[TEXT("In")] = 0.5;
		const uint32 RevisionBeforeEditBack = Definition->GetCacheRevision();
		FRigMapperValidationContext EditBackContext;
		TestTrue(TEXT("The edited-back definition stays valid"), Definition->Validate(&EditBackContext));
		TestNotEqual(TEXT("Validating content edited back after a cache clear advances the revision"),
			Definition->GetCacheRevision(), RevisionBeforeEditBack);
		// Breaking it again the same way must advance it too, or the node keeps evaluating the old mapping.
		const uint32 RevisionWhenRepaired = Definition->GetCacheRevision();
		Definition->Features.WeightedSums[0].Inputs.Add(TEXT("Loop"), 1.0);
		FRigMapperValidationContext BreakContext;
		TestFalse(TEXT("The broken definition fails validation"), Definition->Validate(&BreakContext));
		TestNotEqual(TEXT("Validating the break advances the revision"), Definition->GetCacheRevision(), RevisionWhenRepaired);
	}
	{
		// JSON loading can mark a cyclic layer validated. Dropping only the cyclic term would bake A from In alone, a
		// mapping that silently differs, so the bake must fail and leave the baked definition untouched.
		URigMapperDefinition* Layer0 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Layer0->Inputs = { TEXT("In") };
		FRigMapperWsFeature A(TEXT("A"));
		A.Inputs.Add(TEXT("B"), 1.0);
		A.Inputs.Add(TEXT("In"), 1.0);
		FRigMapperWsFeature B(TEXT("B"));
		B.Inputs.Add(TEXT("A"), 1.0);
		Layer0->Features.WeightedSums = { A, B };
		Layer0->Outputs = { { TEXT("Mid"), TEXT("A") } };
		Layer0->bValidated = true;
		URigMapperDefinition* Layer1 = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Layer1->Inputs = { TEXT("Mid") };
		FRigMapperWsFeature Pass(TEXT("Pass"));
		Pass.Inputs.Add(TEXT("Mid"), 1.0);
		Layer1->Features.WeightedSums.Add(Pass);
		Layer1->Outputs = { { TEXT("Out"), TEXT("Pass") } };
		URigMapperLinkedDefinitions* Linked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Linked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Linked->SourceDefinitions = { Layer0, Layer1 };
		FRigMapperValidationContext Context;
		TestFalse(TEXT("A bake through a cycle fails"), Linked->BakeDefinitions(&Context));
		TestTrue(TEXT("The failed bake leaves the baked definition empty"), Linked->BakedDefinition->Outputs.IsEmpty()
			&& Linked->BakedDefinition->Features.WeightedSums.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperWeightedSumDuplicateInputTest, "RigMapper.RigMapperWeightedSumDuplicateInput", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperWeightedSumDuplicateInputTest::RunTest(const FString& InParameters)
{
	// The inputs map is keyed by driver name, so a driver listed twice used to keep only its last weight.
	// Two links from one driver must evaluate as their summed weight.
	const FString Json = TEXT(R"({
		"inputs": ["In"],
		"features": {
			"Sum": { "type": "weighted_sum", "input_features": ["In", "In"], "params": { "weights": [0.25, 0.5] } }
		},
		"outputs": { "Out": "Sum" }
	})");

	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	AddExpectedMessagePlain(TEXT("lists input In more than once"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	if (!TestTrue(TEXT("Definition with a repeated weighted-sum driver loads"), Definition->LoadFromJsonString(Json)))
	{
		return false;
	}
	if (!TestEqual(TEXT("One weighted sum"), Definition->Features.WeightedSums.Num(), 1))
	{
		return false;
	}
	const double* Weight = Definition->Features.WeightedSums[0].Inputs.Find(TEXT("In"));
	if (TestNotNull(TEXT("Repeated driver is kept"), Weight))
	{
		TestEqual(TEXT("Repeated driver weights are summed"), *Weight, 0.75);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperExportUnsupportedMathOpTest, "RigMapper.RigMapperExportUnsupportedMathOp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperExportUnsupportedMathOpTest::RunTest(const FString& Parameters)
{
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	Definition->Inputs = { TEXT("A"), TEXT("B") };
	FRigMapperMathFeature MathOp(TEXT("Smallest"));
	MathOp.Operation = ERigMapperMathOperation::Min;
	MathOp.Inputs.AddDefaulted_GetRef().NodeName = TEXT("A");
	MathOp.Inputs.AddDefaulted_GetRef().NodeName = TEXT("B");
	Definition->Features.MathOps.Add(MathOp);
	Definition->Outputs.Add(TEXT("Out"), TEXT("Smallest"));
	FRigMapperValidationContext Context;
	if (!TestTrue(TEXT("The math definition validates"), Definition->Validate(&Context)))
	{
		return false;
	}
	FString Json;
	TestTrue(TEXT("A supported operation exports"), Definition->ExportAsJsonString(Json));

	// Edited directly, so the validated flag predates it.
	Definition->Features.MathOps[0].Operation = static_cast<ERigMapperMathOperation>(MAX_uint8);
	TestTrue(TEXT("The flag still reports the old validation"), Definition->WasDefinitionValidated());
	TestFalse(TEXT("An operation the importer rejects is not exported"), Definition->ExportAsJsonString(Json));
	return true;
}

namespace UE::RigMapper::Tests::Private
{
	/**
	 * One input scaled by a single weighted sum: Out = Weight * In. The upper bound equals the weight, so a unit
	 * input is not clamped, and the loader does not warn about a weight total above 1 without a bound.
	 */
	static URigMapperDefinition* MakeScaleDefinition(double InWeight)
	{
		const FString Json = FString::Printf(TEXT(R"({
			"inputs": ["In"],
			"features": {
				"Scale": { "type": "weighted_sum", "input_features": ["In"], "params": { "weights": [%f], "max": %f } }
			},
			"outputs": { "Out": "Scale" }
		})"), InWeight, InWeight);

		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		return Definition->LoadFromJsonString(Json) ? Definition : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperReloadDefinitionTest, "RigMapper.RigMapperReloadDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperReloadDefinitionTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::Tests::Private;

	const URigMapperDefinition* Doubling = MakeScaleDefinition(2.0);
	const URigMapperDefinition* Tripling = MakeScaleDefinition(3.0);
	if (!TestNotNull(TEXT("The doubling definition loads"), Doubling) || !TestNotNull(TEXT("The tripling definition loads"), Tripling))
	{
		return false;
	}

	const FName InputName(TEXT("In"));
	const FName OutputName(TEXT("Out"));

	FacialRigMapping::FRigMapper RigMapper;
	if (!TestTrue(TEXT("The first definition loads into the rig mapper"), RigMapper.LoadDefinition(Doubling)))
	{
		return false;
	}
	RigMapper.SetDirectValue(InputName, 1.0);
	const TMap<FName, double> FirstOutputs = RigMapper.GetOutputValues();
	const double* FirstOutput = FirstOutputs.Find(OutputName);
	if (TestNotNull(TEXT("The first definition evaluates"), FirstOutput))
	{
		TestEqual(TEXT("The first definition doubles its input"), *FirstOutput, 2.0);
	}

	// The same rig mapper reloaded: its nodes must come from the second definition only.
	if (!TestTrue(TEXT("The second definition loads into the same rig mapper"), RigMapper.LoadDefinition(Tripling)))
	{
		return false;
	}
	RigMapper.SetDirty();
	RigMapper.SetDirectValue(InputName, 1.0);
	const TMap<FName, double> ReloadedOutputs = RigMapper.GetOutputValues();
	const double* ReloadedOutput = ReloadedOutputs.Find(OutputName);
	if (TestNotNull(TEXT("The reloaded rig mapper evaluates"), ReloadedOutput))
	{
		TestEqual(TEXT("The reloaded rig mapper evaluates the second definition, not the first"), *ReloadedOutput, 3.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperFailedJsonLoadTest, "RigMapper.RigMapperFailedJsonLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperFailedJsonLoadTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::Tests::Private;

	URigMapperDefinition* Definition = MakeScaleDefinition(2.0);
	if (!TestNotNull(TEXT("The original definition loads"), Definition))
	{
		return false;
	}
	FString OriginalJson;
	if (!TestTrue(TEXT("The original definition exports"), Definition->ExportAsJsonString(OriginalJson)))
	{
		return false;
	}
	const uint32 OriginalHash = Definition->ComputeContentHash();

	// A processor compiles the definition into the shared cache, so the failed loads below have a compiled rig mapper
	// to keep, and each evaluation shows whether the cached one still matches the content.
	const TFunction<float()> EvaluateScale = [Definition]()
	{
		FRigMapperProcessor Processor(Definition);
		FRigMapperProcessor::FPoseValues OutValues;
		if (!Processor.IsValid() || !Processor.EvaluateFrame({ TEXT("In") }, { 1.0f }, OutValues) || OutValues.Num() != 1)
		{
			return -1.0f;
		}
		return OutValues[0].Get(-1.0f);
	};
	ON_SCOPE_EXIT
	{
		FRigMapperDefinitionsSingleton::Get().ClearFromCache(Definition);
	};
	if (!TestEqual(TEXT("The original definition doubles its input"), EvaluateScale(), 2.0f))
	{
		return false;
	}
	const uint32 OriginalCacheRevision = Definition->GetCacheRevision();

	int32 CreatedBroadcasts = 0;
	const FDelegateHandle CreatedHandle = Definition->OnRigMapperDefinitionCreated.AddLambda([&CreatedBroadcasts]()
	{
		++CreatedBroadcasts;
	});
	ON_SCOPE_EXIT
	{
		Definition->OnRigMapperDefinitionCreated.Remove(CreatedHandle);
	};

	const TFunction<void(const TCHAR*)> ExpectUnchanged =
		[this, Definition, &OriginalJson, OriginalHash, OriginalCacheRevision, &CreatedBroadcasts, &EvaluateScale](const TCHAR* InCase)
	{
		FString Json;
		TestTrue(FString::Printf(TEXT("%s: the definition is still valid"), InCase), Definition->WasDefinitionValidated());
		TestTrue(FString::Printf(TEXT("%s: the definition still exports"), InCase), Definition->ExportAsJsonString(Json));
		TestEqual(FString::Printf(TEXT("%s: the content is unchanged"), InCase), Json, OriginalJson);
		TestEqual(FString::Printf(TEXT("%s: the content hash is unchanged"), InCase),
			static_cast<int64>(Definition->ComputeContentHash()), static_cast<int64>(OriginalHash));
		TestEqual(FString::Printf(TEXT("%s: the compiled rig mapper is kept"), InCase),
			static_cast<int64>(Definition->GetCacheRevision()), static_cast<int64>(OriginalCacheRevision));
		TestEqual(FString::Printf(TEXT("%s: the definition still doubles its input"), InCase), EvaluateScale(), 2.0f);
		TestEqual(FString::Printf(TEXT("%s: no load is announced"), InCase), CreatedBroadcasts, 0);
	};

	AddExpectedMessagePlain(TEXT("Could not deserialize json data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("Text that is not JSON is rejected"), Definition->LoadFromJsonString(TEXT("not json")));
	ExpectUnchanged(TEXT("Not JSON"));

	// Parseable, but the outputs reference a feature that does not exist.
	const FString InvalidJson = TEXT(R"({
		"inputs": ["Other"],
		"features": {
			"Half": { "type": "weighted_sum", "input_features": ["Other"], "params": { "weights": [0.5] } }
		},
		"outputs": { "Out": "Missing" }
	})");
	AddExpectedMessagePlain(TEXT("Could not find corresponding input/feature for output"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("was not loaded from json"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("Parseable but invalid JSON is rejected"), Definition->LoadFromJsonString(InvalidJson));
	ExpectUnchanged(TEXT("Invalid definition"));

	// Every section loads, but the SDK feature has no keys: only the full validation rejects it.
	const FString NoKeysJson = TEXT(R"({
		"inputs": ["Other"],
		"features": {
			"Curve": { "type": "sdk", "input_features": ["Other"], "params": { "in_val": [], "out_val": [] } }
		},
		"outputs": { "Out": "Curve" }
	})");
	// Warned about by the SDK loader and again by the full validation.
	AddExpectedMessagePlain(TEXT("Not enough keys for SDK feature"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessagePlain(TEXT("was not loaded from json"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("JSON that only fails the full validation is rejected"), Definition->LoadFromJsonString(NoKeysJson));
	ExpectUnchanged(TEXT("SDK feature without keys"));

	// A valid load still replaces the content.
	const URigMapperDefinition* Tripling = MakeScaleDefinition(3.0);
	FString TriplingJson;
	if (TestNotNull(TEXT("The replacement definition loads"), Tripling)
		&& TestTrue(TEXT("The replacement exports"), Tripling->ExportAsJsonString(TriplingJson)))
	{
		TestTrue(TEXT("Valid JSON loads"), Definition->LoadFromJsonString(TriplingJson));
		FString LoadedJson;
		TestTrue(TEXT("The reloaded definition exports"), Definition->ExportAsJsonString(LoadedJson));
		TestEqual(TEXT("A valid load replaces the content"), LoadedJson, TriplingJson);
		TestNotEqual(TEXT("A valid load clears the compiled rig mapper"),
			static_cast<int64>(Definition->GetCacheRevision()), static_cast<int64>(OriginalCacheRevision));
		TestEqual(TEXT("After a valid load the definition triples its input"), EvaluateScale(), 3.0f);
		TestEqual(TEXT("A valid load is announced once"), CreatedBroadcasts, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperProcessorInterpTest, "RigMapper.RigMapperProcessorInterp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperProcessorInterpTest::RunTest(const FString& Parameters)
{
	// Each output passes its input through, so the outputs show the input values after gap filling.
	const FString Json = TEXT(R"({
		"inputs": ["A", "B", "C"],
		"features": {
			"PassA": { "type": "weighted_sum", "input_features": ["A"], "params": { "weights": [1.0] } },
			"PassB": { "type": "weighted_sum", "input_features": ["B"], "params": { "weights": [1.0] } },
			"PassC": { "type": "weighted_sum", "input_features": ["C"], "params": { "weights": [1.0] } }
		},
		"outputs": { "OutA": "PassA", "OutB": "PassB", "OutC": "PassC" }
	})");
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!TestTrue(TEXT("The pass-through definition loads"), Definition->LoadFromJsonString(Json)))
	{
		return false;
	}
	// The processor compiles the definition into the process-wide cache; this transient one must not stay there.
	ON_SCOPE_EXIT
	{
		FRigMapperDefinitionsSingleton::Get().ClearFromCache(Definition);
	};
	FRigMapperProcessor Processor(Definition);
	if (!TestTrue(TEXT("The processor is valid"), Processor.IsValid()))
	{
		return false;
	}

	const TArray<FName> CurveNames = { TEXT("A"), TEXT("B"), TEXT("C") };
	// Out of time order on purpose: interpolation follows the frame times, the output keeps the input order.
	const TArray<FFrameTime> FrameTimes = { FFrameTime(0), FFrameTime(20), FFrameTime(5), FFrameTime(30) };
	TArray<FRigMapperProcessor::FPoseValues> InFrameValues;
	InFrameValues.SetNum(FrameTimes.Num());
	for (FRigMapperProcessor::FPoseValues& Frame : InFrameValues)
	{
		Frame.SetNum(CurveNames.Num());
	}
	// A is keyed at times 0 and 30, B only at time 20, and C never.
	InFrameValues[0][0] = 0.0f;
	InFrameValues[3][0] = 3.0f;
	InFrameValues[1][1] = 4.0f;

	TArray<FRigMapperProcessor::FPoseValues> OutFrameValues;
	if (!TestTrue(TEXT("Interpolated evaluation succeeds"),
			Processor.EvaluateFrames_Interp(CurveNames, InFrameValues, OutFrameValues, FrameTimes))
		|| !TestEqual(TEXT("One output frame per input frame"), OutFrameValues.Num(), InFrameValues.Num()))
	{
		return false;
	}

	const TArray<FName>& OutputNames = Processor.GetOutputNames();
	const int32 OutA = OutputNames.Find(TEXT("OutA"));
	const int32 OutB = OutputNames.Find(TEXT("OutB"));
	const int32 OutC = OutputNames.Find(TEXT("OutC"));
	if (!TestTrue(TEXT("All outputs are present"), OutA != INDEX_NONE && OutB != INDEX_NONE && OutC != INDEX_NONE))
	{
		return false;
	}

	// Checked before any output value is indexed, so a short pose fails the test instead of reading out of bounds.
	const auto HasValuePerOutput = [this, &OutputNames](const TArray<FRigMapperProcessor::FPoseValues>& InFrames, const TCHAR* InWhat)
	{
		for (int32 FrameIndex = 0; FrameIndex < InFrames.Num(); ++FrameIndex)
		{
			if (!TestEqual(FString::Printf(TEXT("%s frame %d has one value per output"), InWhat, FrameIndex), InFrames[FrameIndex].Num(), OutputNames.Num()))
			{
				return false;
			}
		}
		return true;
	};
	if (!HasValuePerOutput(OutFrameValues, TEXT("Interpolated")))
	{
		return false;
	}

	const TFunction<void(const TCHAR*, int32, int32, float)> TestValue =
		[this, &OutFrameValues](const TCHAR* InWhat, int32 InFrame, int32 InOutput, float InExpected)
	{
		const TOptional<float>& Value = OutFrameValues[InFrame][InOutput];
		if (TestTrue(FString::Printf(TEXT("%s is set"), InWhat), Value.IsSet()))
		{
			TestEqual(InWhat, Value.GetValue(), InExpected, KINDA_SMALL_NUMBER);
		}
	};
	TestValue(TEXT("A keyed at time 0"), 0, OutA, 0.0f);
	TestValue(TEXT("A at time 5 is interpolated by time"), 2, OutA, 0.5f);
	TestValue(TEXT("A at time 20 is interpolated by time"), 1, OutA, 2.0f);
	TestValue(TEXT("A keyed at time 30"), 3, OutA, 3.0f);
	TestValue(TEXT("B holds its only key before it (time 0)"), 0, OutB, 4.0f);
	TestValue(TEXT("B holds its only key before it (time 5)"), 2, OutB, 4.0f);
	TestValue(TEXT("B keyed at time 20"), 1, OutB, 4.0f);
	TestValue(TEXT("B holds its only key after it (time 30)"), 3, OutB, 4.0f);
	for (int32 FrameIndex = 0; FrameIndex < OutFrameValues.Num(); ++FrameIndex)
	{
		TestFalse(FString::Printf(TEXT("C, never keyed, stays unset in frame %d"), FrameIndex), OutFrameValues[FrameIndex][OutC].IsSet());
	}
	TestFalse(TEXT("The input frames are not modified"), InFrameValues[2][0].IsSet());

	// Subframes at a large frame number: 2^29 + 2^-24 does not fit a double, so converting the times before
	// subtracting them would make the first two times equal and leave the middle value at its previous key.
	const FFrameNumber LargeFrame(1 << 29);
	const TArray<FFrameTime> SubframeTimes =
	{
		FFrameTime(LargeFrame, 0.0f),
		FFrameTime(LargeFrame, 1.0f / 16777216.0f),
		FFrameTime(LargeFrame, 1.0f / 8388608.0f)
	};
	TArray<FRigMapperProcessor::FPoseValues> SubframeValues;
	SubframeValues.SetNum(SubframeTimes.Num());
	for (FRigMapperProcessor::FPoseValues& Frame : SubframeValues)
	{
		Frame.SetNum(CurveNames.Num());
	}
	SubframeValues[0][0] = 0.0f;
	SubframeValues[2][0] = 1.0f;
	TArray<FRigMapperProcessor::FPoseValues> SubframeOutValues;
	if (TestTrue(TEXT("Subframe evaluation succeeds"), Processor.EvaluateFrames_Interp(CurveNames, SubframeValues, SubframeOutValues, SubframeTimes))
		&& TestEqual(TEXT("One subframe output frame per input frame"), SubframeOutValues.Num(), SubframeValues.Num())
		&& HasValuePerOutput(SubframeOutValues, TEXT("Subframe")))
	{
		const TOptional<float>& MiddleValue = SubframeOutValues[1][OutA];
		if (TestTrue(TEXT("The middle subframe value is set"), MiddleValue.IsSet()))
		{
			TestEqual(TEXT("A subframe between two keys is interpolated at a large frame number"), MiddleValue.GetValue(), 0.5f, KINDA_SMALL_NUMBER);
		}
	}

	// Keys further apart than a 32 bit frame number can express: their difference must not wrap around.
	const TArray<FFrameTime> WideTimes =
	{
		FFrameTime(FFrameNumber(TNumericLimits<int32>::Min())),
		FFrameTime(FFrameNumber(0)),
		FFrameTime(FFrameNumber(TNumericLimits<int32>::Max()))
	};
	TArray<FRigMapperProcessor::FPoseValues> WideValues;
	WideValues.SetNum(WideTimes.Num());
	for (FRigMapperProcessor::FPoseValues& Frame : WideValues)
	{
		Frame.SetNum(CurveNames.Num());
	}
	WideValues[0][0] = 0.0f;
	WideValues[2][0] = 1.0f;
	TArray<FRigMapperProcessor::FPoseValues> WideOutValues;
	if (TestTrue(TEXT("Evaluation over a wide time range succeeds"), Processor.EvaluateFrames_Interp(CurveNames, WideValues, WideOutValues, WideTimes))
		&& TestEqual(TEXT("One wide output frame per input frame"), WideOutValues.Num(), WideValues.Num())
		&& HasValuePerOutput(WideOutValues, TEXT("Wide range")))
	{
		const TOptional<float>& WideMiddleValue = WideOutValues[1][OutA];
		if (TestTrue(TEXT("The middle value over a wide time range is set"), WideMiddleValue.IsSet()))
		{
			TestEqual(TEXT("Keys further apart than 32 bits of frames are interpolated"), WideMiddleValue.GetValue(), 0.5f, KINDA_SMALL_NUMBER);
		}
	}

	AddExpectedMessagePlain(TEXT("frame times were given for"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	const TArray<FFrameTime> TooFewFrameTimes = { FFrameTime(0) };
	TestFalse(TEXT("A frame time count that does not match the frames is rejected"),
		Processor.EvaluateFrames_Interp(CurveNames, InFrameValues, OutFrameValues, TooFewFrameTimes));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperSdkTiedKeysTest, "RigMapper.RigMapperSdkTiedKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSdkTiedKeysTest::RunTest(const FString& Parameters)
{
	// Two keys at input 0 make a step: the curve reaches -1 from below and leaves from 1 above. Their order is the
	// only thing that says which side is which, so loading, exporting and evaluating must all keep it.
	const TArray<FRigMapperSdkKey> FileOrder = { { -1.0, 0.0 }, { 0.0, -1.0 }, { 0.0, 1.0 }, { 1.0, 2.0 } };
	const FString Json = TEXT(R"({
		"inputs": ["In"],
		"features": {
			"Step": { "type": "sdk", "input_features": ["In"], "params": { "in_val": [-1.0, 0.0, 0.0, 1.0], "out_val": [0.0, -1.0, 1.0, 2.0] } }
		},
		"outputs": { "Out": "Step" }
	})");
	const auto TestKeyOrder = [this, &FileOrder](const TCHAR* InWhat, const URigMapperDefinition* InDefinition)
	{
		if (!TestEqual(FString::Printf(TEXT("%s: one SDK"), InWhat), InDefinition->Features.SDKs.Num(), 1))
		{
			return;
		}
		const TArray<FRigMapperSdkKey>& Keys = InDefinition->Features.SDKs[0].Keys;
		if (TestEqual(FString::Printf(TEXT("%s: key count"), InWhat), Keys.Num(), FileOrder.Num()))
		{
			for (int32 KeyIndex = 0; KeyIndex < Keys.Num(); ++KeyIndex)
			{
				TestEqual(FString::Printf(TEXT("%s: key %d input"), InWhat, KeyIndex), Keys[KeyIndex].In, FileOrder[KeyIndex].In);
				TestEqual(FString::Printf(TEXT("%s: key %d output"), InWhat, KeyIndex), Keys[KeyIndex].Out, FileOrder[KeyIndex].Out);
			}
		}
	};

	URigMapperDefinition* Loaded = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!TestTrue(TEXT("The step definition loads"), Loaded->LoadFromJsonString(Json)))
	{
		return false;
	}
	TestKeyOrder(TEXT("Loaded"), Loaded);
	FString Exported;
	URigMapperDefinition* Reloaded = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (TestTrue(TEXT("The step definition exports"), Loaded->ExportAsJsonString(Exported))
		&& TestTrue(TEXT("The export loads"), Reloaded->LoadFromJsonString(Exported)))
	{
		TestKeyOrder(TEXT("Round trip"), Reloaded);
		FString ReExported;
		TestTrue(TEXT("The round trip exports"), Reloaded->ExportAsJsonString(ReExported));
		TestEqual(TEXT("The export and load round trip is lossless"), ReExported, Exported);
	}

	// Built directly rather than loaded, so the evaluator's own sorting is checked independently of the loader's.
	URigMapperDefinition* Built = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Built->Inputs.Add(TEXT("In"));
	FRigMapperSdkFeature Step(TEXT("Step"));
	Step.Input = TEXT("In");
	Step.Keys = FileOrder;
	Built->Features.SDKs.Add(Step);
	Built->Outputs.Add(TEXT("Out"), TEXT("Step"));
	if (!TestTrue(TEXT("The built step definition validates"), Built->Validate()))
	{
		return false;
	}
	FRigMapperProcessor Processor(Built);
	if (!TestTrue(TEXT("The processor is valid"), Processor.IsValid()))
	{
		return false;
	}
	const TArray<FName> InputNames = { TEXT("In") };
	const auto TestEvaluated = [this, &Processor, &InputNames](float InInput, float InExpected)
	{
		FRigMapperProcessor::FPoseValues InputValues;
		InputValues.Add(InInput);
		FRigMapperProcessor::FPoseValues OutputValues;
		const FString What = FString::Printf(TEXT("Step at %.2f"), InInput);
		if (TestTrue(FString::Printf(TEXT("%s evaluates"), *What), Processor.EvaluateFrame(InputNames, InputValues, OutputValues))
			&& TestEqual(FString::Printf(TEXT("%s has one output"), *What), OutputValues.Num(), 1)
			&& TestTrue(FString::Printf(TEXT("%s is set"), *What), OutputValues[0].IsSet()))
		{
			TestEqual(*What, OutputValues[0].GetValue(), InExpected, KINDA_SMALL_NUMBER);
		}
	};
	TestEvaluated(-0.5f, -0.5f);
	TestEvaluated(0.0f, -1.0f);
	TestEvaluated(0.5f, 1.5f);
	return true;
}

#endif