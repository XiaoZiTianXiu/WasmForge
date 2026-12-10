// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMCompiler/RigVMCodeConverter.h"

#include "IGameplayProvider.h"
#include "RigVMCompiler/RigVMCodeEnvironment.h"
#include "RigVMDeveloperModule.h"
#include "RigVMObjectVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopedSlowTask.h"
#include "Widgets/SRigVMExecutionStackView.h"
#include "Algo/Sort.h"
#include "StructUtils/UserDefinedStruct.h"
#include "Engine/UserDefinedEnum.h"
#include "RigVMPropertyUtils.h"

FRigVMCodeConverter::FRigVMCodeConverter(IRigVMEditorAssetInterface* InEditorAsset, const FRigVMCodeConversionSettings& InSettings)
	: EditorAsset(InEditorAsset)
	, Settings(InSettings)
{
	FScopedSlowTask SlowTask(16.f, FText());

	if (!AcquireFromVM())
	{
		return;
	}

	RunConversion(SlowTask);
}

bool FRigVMCodeConverter::AcquireFromVM()
{
	if (!ensureMsgf(EditorAsset, TEXT("FRigVMCodeConverter: EditorAsset is null")))
	{
		bHasError = true;
		return false;
	}
	VM = EditorAsset->GetVM(true);
	if (!ensureMsgf(VM, TEXT("FRigVMCodeConverter: VM is null for asset '%s'"), *EditorAsset->GetObject()->GetPathName()))
	{
		bHasError = true;
		return false;
	}
	if (!ensureMsgf(!VM->IsNativized(), TEXT("FRigVMCodeConverter: VM '%s' is already nativized"), *VM->GetPathName()))
	{
		bHasError = true;
		return false;
	}

	ByteCode = &VM->GetByteCode();
	Instructions = ByteCode->GetInstructions();

	// RunConversion reads the source through these members, so a function's own compilation data
	// can be substituted without the conversion itself knowing which it came from.
	if (VM->ExternalPropertyPaths.Num() != VM->ExternalPropertyPathDescriptions.Num())
	{
		VM->RefreshExternalPropertyPaths();
	}
	LiteralMemory = &VM->GetDefaultLiteralMemory();
	WorkMemory = &VM->GetDefaultWorkMemory();
	ExternalPropertyPaths = &VM->ExternalPropertyPaths;
	SourceVariables = EditorAsset->GetAssetVariables();
	SourceFunctions = VM->GetFunctions();

	if (!ProcessDependency(VM->GetClass()))
	{
		return false;
	}

	Json = inja::json::object();

	const FString PackagePath = EditorAsset->GetObject()->GetOutermost()->GetName();
	PackageName = FPaths::GetCleanFilename(PackagePath);

	Json["AssetName"] = ToJson(PackageName);
	Json["PackagePath"] = ToJson(PackagePath);
	Json["EditorObjectPathName"] = ToJson(EditorAsset->GetObject()->GetPathName());
	Json["TargetModule"] = ToJson(Settings.TargetModule);
	const UScriptStruct* ExecuteContextStruct = EditorAsset->GetRigVMClientHost()->GetRigVMExecuteContextStruct();
	Json["PublicDataContextStruct"] = ToJson(ExecuteContextStruct->GetStructCPPName());
	if (!ProcessDependency(ExecuteContextStruct))
	{
		return false;
	}
	// Read before discovery force-creates the registry, so this stays empty when the CVar is off.
	Json["LocalizedRegistry"] = ToJson(VM->GetLocalizedRegistryAsString());

	// Keys only the per-asset templates read; a shared function has no VM to describe.
	// Prefer the hash the caller captured before generation recompiled the asset: this VM was built
	// with nativization off and every public function forced to a callable, so its own hash describes
	// a VM that only exists inside the command and would never be matched at runtime.
	const uint32 VMHash = Settings.CanonicalVMHash.Get(VM->GetVMHash());
	Json["VMHash"] = VMHash;
	UE_LOGF(LogRigVMDeveloper, Display, "Converting VM '%ls' with hash %lu (%ls).", *VM->GetPathName(), VMHash,
		Settings.CanonicalVMHash.IsSet() ? TEXT("captured before recompile") : TEXT("read from this VM"));

	return true;
}

void FRigVMCodeConverter::RunConversion(FScopedSlowTask& SlowTask)
{
	Blocks.Reserve(ByteCode->NumBranches());
	for (int32 BranchIndex = 0; BranchIndex < ByteCode->NumBranches(); ++BranchIndex)
	{
		Blocks.Add(ByteCode->GetBranch(BranchIndex));
	}
	for (int32 InstructionIndex = 0; InstructionIndex < Instructions.Num(); InstructionIndex++)
	{
		const FRigVMInstruction& Instruction = Instructions[InstructionIndex];
		if (Instruction.OpCode != ERigVMOpCode::RunInstructions)
		{
			continue;
		}
			
		const FRigVMRunInstructionsOp& RunInstructionsOp = ByteCode->GetOpAt<FRigVMRunInstructionsOp>(Instruction);
		const int32 First = RunInstructionsOp.StartInstruction;
		const int32 Last = RunInstructionsOp.EndInstruction;
		if (Last < First)
		{
			continue;
		}
		if (RunInstructionBranches.Contains({First, Last}))
		{
			continue;
		}

		FRigVMBranchInfo Branch;
		Branch.Label = TEXT("RunInstructions");
		Branch.FirstInstruction = First;
		Branch.LastInstruction = Last;
		Branch.InstructionIndex = Instruction.Index;
		Branch.Index = Blocks.Num();

		Blocks.Add(Branch);
		RunInstructionBranches.Add({First, Last}, Branch.Index);
	}

	// Task 0: Discover User Defined Types
	// Before every producer below, so the canonical to nativized name remap is already in place
	// by the time any of them emits a type string.
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(0.f, NSLOCTEXT("RigVMCodeConverter", "DiscoveringUserDefinedTypes", "Discovering User Defined Types..."));
	if (!DiscoverUserDefinedTypes())
	{
		return;
	}

	// Task 1: Parse External Variables
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(0.f, NSLOCTEXT("RigVMCodeConverter", "ParsingExternalVariables", "Parsing External Variables..."));
	{
		inja::json JsonVariables = inja::json::array();
		const TArray<FRigVMGraphVariableDescription>& Variables = SourceVariables;
		const int32 MemoryTypeIndex = (int32)ERigVMMemoryType::External;
		PromotedVariableArgumentNames.Reset();
		PromotedVariableArgumentNames.Reserve(Variables.Num());
		for (int32 VariableIndex = 0; VariableIndex < Variables.Num(); VariableIndex++)
		{
			const FRigVMGraphVariableDescription& Variable = Variables[VariableIndex];
			JsonVariables.push_back(ToJson(Variable));
			PropertyMap.Add({MemoryTypeIndex, VariableIndex}, VariableIndex);
			PromotedVariableArgumentNames.Add(GetPromotedVariableArgumentName(Variable.Name));
		}

		Json["Variables"] = JsonVariables;
	}

	// Task 2: Setup block and callable index per instruction
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "SetupBlockAndCallableIndices", "Parsing Block / Callable Lookup..."));
	BlockIndexPerInstruction.SetNum(Instructions.Num());
	CallableIndexPerInstruction.SetNum(Instructions.Num());
	for (int32 Index = 0; Index < Instructions.Num(); Index++)
	{
		BlockIndexPerInstruction[Index] = INDEX_NONE;
		CallableIndexPerInstruction[Index] = INDEX_NONE;
	}

	for (int32 BlockIndex = 0; BlockIndex < Blocks.Num(); BlockIndex++)
	{
		const FRigVMBranchInfo& Block = Blocks[BlockIndex];
		if (Block.Label == FRigVMStruct::ControlFlowCompletedName ||
			Block.FirstInstruction > Block.LastInstruction)
		{
			continue;
		}
		for (int32 InstructionIndex = Block.FirstInstruction; InstructionIndex <= FMath::Max(Block.FirstInstruction, Block.LastInstruction); InstructionIndex++)
		{
			if(BlockIndexPerInstruction[InstructionIndex] == INDEX_NONE)
			{
				BlockIndexPerInstruction[InstructionIndex] = Block.Index;
			}
			else
			{
				const FRigVMBranchInfo& PreviousBlock = Blocks[BlockIndexPerInstruction[InstructionIndex]];
				int32 Num = FMath::Max(Block.FirstInstruction, Block.LastInstruction) - Block.FirstInstruction + 1; 
				int32 PreviousNum = FMath::Max(PreviousBlock.FirstInstruction, PreviousBlock.LastInstruction) - PreviousBlock.FirstInstruction + 1;
				if (PreviousNum > Num)
				{
					BlockIndexPerInstruction[InstructionIndex] = Block.Index;
				}
			}
		}
	}

	for (int32 CallableIndex = 0; CallableIndex < ByteCode->NumCallables(); CallableIndex++)
	{
		const FRigVMCallableInfo* Callable = ByteCode->GetCallable(CallableIndex);
		for (int32 InstructionIndex = Callable->FirstInstruction; InstructionIndex <= Callable->LastInstruction; InstructionIndex++)
		{
			if (!ensureMsgf(CallableIndexPerInstruction[InstructionIndex] == INDEX_NONE || CallableIndexPerInstruction[InstructionIndex] == Callable->Index,
				TEXT("FRigVMCodeConverter: Instruction %d belongs to multiple callables (%d and %d)"),
				InstructionIndex, CallableIndexPerInstruction[InstructionIndex], Callable->Index))
			{
				bHasError = true;
				return;
			}
			CallableIndexPerInstruction[InstructionIndex] = Callable->Index;
		}

		for (int32 ArgumentIndex = 0; ArgumentIndex < Callable->Arguments.Num(); ArgumentIndex++)
		{
			const FRigVMCallableArgument& Argument = Callable->Arguments[ArgumentIndex];
			const int32 MemoryTypeIndex = (int32)Argument.ForwardedOperand.GetMemoryType();
			CallableArgumentMap.Add(
				{MemoryTypeIndex, Argument.ForwardedOperand.GetRegisterIndex()},
				{Callable->Index, ArgumentIndex, Argument.Name});
		}
	}

	{
		// Task 3: Parse Unique 2D Arrays
		if (SlowTask.ShouldCancel())
		{
			return;
		}
		SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseUnique2DArrays", "Parsing 2D Arrays..."));
		{
			const TArray<const FRigVMMemoryStorageStruct*> MemoryStructsFor2DArrays = {
				LiteralMemory,
				WorkMemory
			};
			TSet<FString> Unique2DNativeTypes;
			inja::json Json2DNativeTypes = inja::json::array();

			for (const FRigVMMemoryStorageStruct* MemoryStruct : MemoryStructsFor2DArrays)
			{
				// A memory storage with no properties never initializes its bag, so null means empty here.
				const UPropertyBag* PropertyBag = MemoryStruct->GetPropertyBagStruct();
				if (PropertyBag == nullptr)
				{
					continue;
				}
				const TConstArrayView<FPropertyBagPropertyDesc> Descriptions = PropertyBag->GetPropertyDescs();
				for (const FPropertyBagPropertyDesc& Description : Descriptions)
				{
					if (Description.ContainerTypes.Num() != 2)
					{
						continue;
					}
				
					if (!ensure(Description.ContainerTypes[0] == EPropertyBagContainerType::Array) ||
						!ensure(Description.ContainerTypes[1] == EPropertyBagContainerType::Array))
					{
						continue; // Skip malformed 2D array description
					}

					const FRigVMGraphVariableDescription VariableDescription = RigVMVariableUtils::VariableDescriptionFromPropertyDesc(Description);
					const FString NativeType = VariableDescription.CPPType;
					const FString BaseNativeType = SanitizeNativeType(RigVMTypeUtils::BaseTypeFromArrayType(RigVMTypeUtils::BaseTypeFromArrayType(NativeType)));
					if (Unique2DNativeTypes.Contains(BaseNativeType))
					{
						continue;
					}
					Unique2DNativeTypes.Add(BaseNativeType);

					const FString OriginalNativeType = SanitizeNativeType(NativeType);
					const FString ArrayNativeType = SanitizeNativeType(FString::Printf(TEXT("F%s_%s_Array"), *PackageName, *BaseNativeType));
					const FString RemappedNativeType = RigVMTypeUtils::ArrayTypeFromBaseType(ArrayNativeType);
					NativeTypeMap.Add(OriginalNativeType, RemappedNativeType);

					inja::json Json2DNativeType = inja::json::object();
					Json2DNativeType["BaseNativeType"] = ToJson(BaseNativeType);
					Json2DNativeType["OriginalNativeType"] = ToJson(OriginalNativeType);
					Json2DNativeType["ArrayNativeType"] = ToJson(ArrayNativeType);
					Json2DNativeType["RemappedNativeType"] = ToJson(RemappedNativeType);
					Json2DNativeTypes.push_back(Json2DNativeType);
				}
			}

			Json["Native2DArrays"] = Json2DNativeTypes;
		}

		inja::json JsonMemory = inja::json::object();

		// Task 4: Parse Literal Memory
		if (SlowTask.ShouldCancel())
		{
			return;
		}
		SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseLiteralMemory", "Parsing Literal Memory..."));
		JsonMemory["Literal"] = ToJson(*LiteralMemory);

		// Task 5: Parse Work Memory
		if (SlowTask.ShouldCancel())
		{
			return;
		}
		SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseWorkMemory", "Parsing Work Memory..."));
		JsonMemory["Work"] = ToJson(*WorkMemory);

		Json["Memory"] = JsonMemory;

		// Task 6: Parse Property Paths
		if (SlowTask.ShouldCancel())
		{
			return;
		}
		SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParsePropertyPaths", "Parsing Property Paths..."));
		
		const TArray<const TArray<FRigVMPropertyPath>*> PropertyPathArrays = {
			&LiteralMemory->GetPropertyPaths(),
			&WorkMemory->GetPropertyPaths(),
			ExternalPropertyPaths
		};
		
		inja::json UniqueJsonPropertyPaths = inja::json::array();
		for(const TArray<FRigVMPropertyPath>* PropertyPathArray : PropertyPathArrays)
		{
			for (const FRigVMPropertyPath& PropertyPath : (*PropertyPathArray))
			{
				const uint32 Hash = GetPropertyPathHash(PropertyPath);
				inja::json JsonPropertyPath = ToJson(PropertyPath);

				if (const int32* ExistingIndex = PropertyPathMap.Find(Hash))
				{
					// Same resolver, different chain: the name carries the head CPP type, so two
					// distinct types that stringify alike land here. Keeping the first would emit
					// a resolver that reads through the wrong type.
					if (UniqueJsonPropertyPaths[*ExistingIndex] != JsonPropertyPath)
					{
						UE_LOGF(LogRigVMDeveloper, Warning,
							"Property path '%ls' resolves two different segment chains; the first is kept "
							"and the second will read through the wrong type.", *PropertyPath.GetName());
					}
					continue;
				}
				PropertyPathMap.Add(Hash, UniqueJsonPropertyPaths.size());
				UniqueJsonPropertyPaths.push_back(MoveTemp(JsonPropertyPath));
			}
		}
		Json["PropertyPaths"] = UniqueJsonPropertyPaths;
	}

	// Task 7: Parse Functions
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	inja::json JsonFunctions = inja::json::array();
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseFunctions", "Parsing Unit Functions..."));
	{
		FRigVMRegistry& Registry = FRigVMRegistry::Get();
		
		const TArray<const FRigVMFunction*>& Functions = SourceFunctions;
		for (const FRigVMFunction* Function : Functions)
		{
			// A VM describes each unit with the signature it had when the VM was compiled, while generated
			// C++ calls the unit's current StaticExecute. If a unit has gained or lost a pin since, the
			// argument list no longer matches and the generated code cannot compile - so refuse here,
			// where the culprit can still be named, rather than emitting a broken translation unit.
			if (Function->Factory == nullptr)
			{
				const FRigVMFunction* GlobalFunction = Registry.FindFunction(*Function->Name);
				if (GlobalFunction && (GlobalFunction->Arguments.Num() != Function->Arguments.Num()))
				{
					UE_LOGF(LogRigVMDeveloper, Error,
						"'%ls' was compiled with %d arguments but now takes %d. Recompile and resave the assets providing it, then nativize again.",
						*Function->Name, Function->Arguments.Num(), GlobalFunction->Arguments.Num());
					bHasError = true;
					return;
				}
			}

			JsonFunctions.push_back(ToJson(Function));
		}
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseSingletonFunctions", "Parsing Missing Singleton Unit Functions..."));
	{
		FRigVMRegistry& Registry = FRigVMRegistry::Get();

		for (int32 InstructionIndex = 0; InstructionIndex < Instructions.Num(); InstructionIndex++)
		{
			const FRigVMInstruction& Instruction = Instructions[InstructionIndex];
			if (Instruction.OpCode != ERigVMOpCode::Execute)
			{
				continue;
			}
			
			const FRigVMExecuteOp& ExecuteOp = ByteCode->GetOpAt<FRigVMExecuteOp>(Instruction);
			const FRigVMFunction* LocalFunction = SourceFunctions[ExecuteOp.CallableIndex];
			if (LocalFunction->Factory == nullptr)
			{
				continue;
			}
			if (!LocalFunction->Factory->IsSingleton())
			{
				continue;
			}
			const FRigVMFunction* GlobalFunction = Registry.FindFunction(*LocalFunction->Name);
			if (!ensureMsgf(GlobalFunction, TEXT("FRigVMCodeConverter: Could not find global function '%s' in registry"), *LocalFunction->Name))
			{
				bHasError = true;
				return;
			}

			// for singleton functions we may need a specific permutation for the native language counterpart - since arbitrary
			// types and void ptr casting may not be available in the target language.
			FRigVMTemplateTypeMap Types;
			const FRigVMOperandArray Operands = ByteCode->GetOperandsForCallableOp(Instruction);
			for (int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
			{
				FName ArgumentName;
				{
					FRigVMRegistryReadLock ReadLock(Registry);
					ArgumentName = GlobalFunction->Factory->GetArgumentNameForOperandIndex(OperandIndex, Operands.Num(), ReadLock);
				}
				int32 ArgumentIndex = GlobalFunction->GetArgumentIndex(ArgumentName);
				if (ArgumentIndex == INDEX_NONE)
				{
					const FString ArgumentNameString = ArgumentName.ToString();
					FString ArgumentNamePrefix, ArgumentNameSuffix;
					if (ArgumentNameString.Split(TEXT("_"), &ArgumentNamePrefix, &ArgumentNameSuffix, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
					{
						ArgumentIndex = GlobalFunction->GetArgumentIndex(*ArgumentNamePrefix);
					}
				}
				if (!ensureMsgf(ArgumentIndex != INDEX_NONE, TEXT("FRigVMCodeConverter: Could not find argument '%s' in function '%s'"), *ArgumentName.ToString(), *GlobalFunction->Name))
				{
					bHasError = true;
					return;
				}

				ArgumentName = GlobalFunction->Arguments[ArgumentIndex].Name;
				if (GlobalFunction->IsFixedSizeArray(ArgumentName))
				{
					continue;
				}

				const FRigVMOperand& Operand = Operands[OperandIndex];
				const FString CPPTypeString = GetNativeTypeForOperand(Operand, InstructionIndex);
				Types.Add(ArgumentName, Registry.GetTypeIndexFromCPPType(CPPTypeString));
			}

			TSharedPtr<FRigVMFunction> CustomFunction = MakeShared<FRigVMFunction>();
			CustomFunction->Factory = GlobalFunction->Factory;
			CustomFunction->Struct = GlobalFunction->Struct;
			CustomFunction->TemplateIndex = GlobalFunction->TemplateIndex;
			CustomFunction->Name = GlobalFunction->Name;

			bool bRequiresCustomFunction = false;
			for (const FRigVMFunctionArgument& Argument : GlobalFunction->Arguments)
			{
				FString Type = Argument.Type;
				if (const TRigVMTypeIndex* TypeIndex = Types.Find(Argument.Name))
				{
					const FString CustomType = Registry.GetType(*TypeIndex).CPPType.ToString();
					if (CustomType != Type)
					{
						bRequiresCustomFunction = true;
						Type = CustomType;
					}
				}
				
				FRigVMFunctionArgument& CustomArgument = CustomFunction->Arguments.AddDefaulted_GetRef();
				CustomArgument.NameString = MakeShared<FString>(Argument.Name);
				CustomArgument.TypeString = MakeShared<FString>(Type);
				CustomArgument.Name = CustomArgument.NameString->operator*();
				CustomArgument.Type = CustomArgument.TypeString->operator*();
				CustomArgument.Direction = Argument.Direction;
			}

			if (!bRequiresCustomFunction)
			{
				continue;
			}

			uint32 CustomFunctionHash = GetTypeHash(CustomFunction->Name);
			for (const FRigVMFunctionArgument& Argument : CustomFunction->Arguments)
			{
				CustomFunctionHash = HashCombine(CustomFunctionHash, GetTypeHash(FString(Argument.Name)));
				CustomFunctionHash = HashCombine(CustomFunctionHash, GetTypeHash(FString(Argument.Type)));
			}

			if (HashToCustomFunction.Contains(CustomFunctionHash))
			{
				CustomFunction = HashToCustomFunction[CustomFunctionHash];
			}
			else
			{
				CustomFunction->Index = GlobalFunction->Factory->GetTemplate()->NumPermutations() + HashToCustomFunction.Num(); 
				JsonFunctions.push_back(ToJson(CustomFunction.Get()));
				HashToCustomFunction.Add(CustomFunctionHash, CustomFunction);
			}
			InstructionToCustomFunction.Add(InstructionIndex, CustomFunction);
		}
	}
	Json["Functions"] = JsonFunctions;

	// Task 8: Parse Blocks
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseBlocks", "Parsing Blocks / Branches..."));
	{
		inja::json JsonBlocks = inja::json::array();
		TArray<FName> BlockNames;

		for (int32 BlockIndex = 0; BlockIndex < Blocks.Num(); BlockIndex++)
		{
			const FRigVMBranchInfo& Block = Blocks[BlockIndex];
			JsonBlocks.push_back(ToJson(Block));

			if (!ensureMsgf(!Block.Label.IsNone(), TEXT("FRigVMCodeConverter: Block %d has no label"), BlockIndex))
			{
				bHasError = true;
				return;
			}
			BlockNames.AddUnique(Block.Label);
		}
		Json["Blocks"] = JsonBlocks;

		inja::json JsonBlockNames = inja::json::array();
		for (const FName& BlockName : BlockNames)
		{
			JsonBlockNames.push_back(ToJson(BlockName));
		}
		Json["BlockNames"] = JsonBlockNames;
	}

	// Task 9: Parse Callables
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseCallables", "Parsing Callables..."));
	{
		const int32 NumCallables = ByteCode->NumCallables();

		// ------------------------------------------------------------------
		// Pre-pass 1: Collect ShortName and FunctionHash per callable, and
		// build the set of inner (invoked) callable indices for each callable.
		// ------------------------------------------------------------------
		TArray<FString> ShortNames;          // sanitized short name per callable index
		TArray<uint32>  Hashes;              // FunctionHash per callable index
		TArray<uint32>  HeaderHashes;        // hash of '<host path>:<function name>' per callable index
		TArray<TArray<int32>> InnerCallables; // indices of callables invoked by each callable

		ShortNames.SetNum(NumCallables);
		Hashes.SetNum(NumCallables);
		HeaderHashes.SetNum(NumCallables);
		InnerCallables.SetNum(NumCallables);

		for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
		{
			const FRigVMCallableInfo* Callable = ByteCode->GetCallable(CallableIndex);
			Hashes[CallableIndex] = Callable->FunctionHash;

			// Callable->Name is FRigVMGraphFunctionHeader::GetHash() - the host path joined to the
			// function name. Hashed from the string, not the FName, so it survives a new session.
			HeaderHashes[CallableIndex] = GetTypeHash(Callable->Name.ToString());

			// Derive the short name the same way ToJson does (strip package prefix).
			FString ShortName = Callable->Name.ToString();
			FString FunctionName;
			if (ShortName.Split(TEXT(":"), nullptr, &FunctionName, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
			{
				ShortName = FunctionName;
			}
			ShortNames[CallableIndex] = SanitizeName(ShortName);

			// Scan instructions within this callable's range for callable ops
			// (InvokeCallable) to determine which other callables it invokes.
			for (int32 InstIdx = Callable->FirstInstruction; InstIdx <= Callable->LastInstruction; InstIdx++)
			{
				if (Instructions[InstIdx].OpCode == ERigVMOpCode::InvokeCallable)
				{
					const FRigVMInvokeCallableOp& Op = ByteCode->GetOpAt<FRigVMInvokeCallableOp>(Instructions[InstIdx]);
					const FRigVMCallableInfo* InvokedCallable = ByteCode->GetCallable(Op.CallableIndex);
					InnerCallables[CallableIndex].AddUnique(InvokedCallable->Index);
				}
			}
		}

		// ------------------------------------------------------------------
		// Pre-pass 2: Build UniqueShortName as '<ShortName>_<HeaderHash>_<FunctionHash>'.
		//
		// Always suffixed: this name is the identity a consumer computes from its own bytecode, so
		// it cannot depend on what else the emitting asset happens to contain. The header hash keeps
		// same-named functions from different assets apart; the content hash keeps two versions of
		// one function apart.
		// ------------------------------------------------------------------
		TArray<FString> UniqueShortNames;
		UniqueShortNames.SetNum(NumCallables);
		for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
		{
			UniqueShortNames[CallableIndex] = FString::Printf(TEXT("%s_%08x_%08x"),
				*ShortNames[CallableIndex], HeaderHashes[CallableIndex], Hashes[CallableIndex]);
		}

		// ------------------------------------------------------------------
		// Pre-pass 3: Determine IsExtracted for each callable (spec req 7).
		// A callable may only be extracted if bExtractCallables is true AND
		// every callable it invokes (recursively) is also extracted.
		// We do a bottom-up pass: mark non-extractable any callable whose
		// inner callable is not extracted, then propagate upward.
		// ------------------------------------------------------------------
		TArray<bool> IsExtracted;
		IsExtracted.Init(Settings.bExtractCallables, NumCallables);

		if (Settings.bExtractCallables)
		{
			// Seed: callables with FunctionHash == 0 are invalid/uncompiled and
			// cannot be extracted. Downstream tasks may add additional seeds
			// (e.g., callables that reference external state or are explicitly
			// excluded by the user).
			for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
			{
				if (Hashes[CallableIndex] == 0)
				{
					IsExtracted[CallableIndex] = false;
				}
			}

			// Iterative fixed-point: propagate non-extractable status upward
			// through the invoke graph until no more changes occur.
			bool bChanged = true;
			while (bChanged)
			{
				bChanged = false;
				for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
				{
					if (!IsExtracted[CallableIndex])
					{
						continue;
					}
					for (const int32 InnerIndex : InnerCallables[CallableIndex])
					{
						if (!IsExtracted[InnerIndex])
						{
							IsExtracted[CallableIndex] = false;
							UE_LOGF(LogRigVMDeveloper, Warning,
								"Callable '%ls' cannot be extracted: inner callable '%ls' (index %d) is not extracted.",
								*UniqueShortNames[CallableIndex],
								*UniqueShortNames[InnerIndex],
								InnerIndex);
							bChanged = true;
							break;
						}
					}
				}
			}
		}

		// ------------------------------------------------------------------
		// Pre-pass 4: Collect the external variables each callable has to take
		// as arguments. An extracted callable is emitted as a standalone unit
		// with no Context, so it cannot reach Context.Variables the way
		// per-asset code does - the variable has to be handed in.
		// ------------------------------------------------------------------
		PromotedVariablesPerCallable.Reset();
		PromotedVariablesPerCallable.SetNum(NumCallables);

		for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
		{
			const FRigVMCallableInfo* Callable = ByteCode->GetCallable(CallableIndex);
			for (int32 InstIdx = Callable->FirstInstruction; InstIdx <= Callable->LastInstruction; InstIdx++)
			{
				const FRigVMOperandArray Operands = ByteCode->GetOperandsForOp(Instructions[InstIdx]);
				for (const FRigVMOperand& Operand : Operands)
				{
					if (Operand.GetMemoryType() == ERigVMMemoryType::External)
					{
						PromotedVariablesPerCallable[CallableIndex].AddUnique(Operand.GetRegisterIndex());
					}
				}
			}
		}

		// A caller has to supply whatever its callees need, so the direct uses travel up
		// the invoke graph. Callable indices are not ordered callees-first, so a single
		// pass can miss a variable that only reaches a caller via a higher-indexed
		// callee - iterate until a pass adds nothing.
		bool bPromotedChanged = true;
		while (bPromotedChanged)
		{
			bPromotedChanged = false;
			for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
			{
				TArray<int32>& PromotedVariables = PromotedVariablesPerCallable[CallableIndex];
				const int32 NumPromotedBefore = PromotedVariables.Num();

				for (const int32 InnerIndex : InnerCallables[CallableIndex])
				{
					// Reading and writing one set would alias; a self-invoke adds nothing anyway.
					if (InnerIndex == CallableIndex)
					{
						continue;
					}

					for (const int32 VariableIndex : PromotedVariablesPerCallable[InnerIndex])
					{
						PromotedVariables.AddUnique(VariableIndex);
					}
				}

				if (PromotedVariables.Num() != NumPromotedBefore)
				{
					bPromotedChanged = true;
				}
			}
		}

		// A callable that stays inline is emitted where Context.Variables is in scope, so
		// it promotes nothing. Dropping those sets leaves every remaining entry meaning
		// exactly "an argument this callable receives", which is what the operand
		// conversion and the templates both read it as.
		for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
		{
			if (!IsExtracted[CallableIndex])
			{
				PromotedVariablesPerCallable[CallableIndex].Reset();
				continue;
			}

			// Argument order fixes the generated struct layout, so it must not depend
			// on the order the fixed point happened to converge in.
			PromotedVariablesPerCallable[CallableIndex].Sort();
		}

		// ------------------------------------------------------------------
		// Emit callable JSON objects with the seven new extraction metadata fields.
		// ------------------------------------------------------------------
		const int32 RigVMObjectVersion = static_cast<int32>(FRigVMObjectVersion::LatestVersion);

		inja::json JsonCallables = inja::json::array();
		for (int32 CallableIndex = 0; CallableIndex < NumCallables; CallableIndex++)
		{
			const FRigVMCallableInfo* Callable = ByteCode->GetCallable(CallableIndex);
			inja::json JsonCallable = ToJson(Callable);

			// 1. IsExtracted (bool) — whether this callable qualifies for nativization
			JsonCallable["IsExtracted"] = IsExtracted[CallableIndex];

			// 2. HeaderHash — identity of the referenced function, independent of its content.
			JsonCallable["HeaderHash"] = HeaderHashes[CallableIndex];

			// 2a. NativizedCallableHash — what the registry keys this callable on. The pair, like the
			// file name, so two assets defining byte identical functions stay distinguishable.
			JsonCallable["NativizedCallableHash"] = FRigVMRegistry_NoLock::GetNativizedCallableKey(
				Callable->Name.ToString(), Hashes[CallableIndex]);

			// 3. UniqueShortName (FString) — '<ShortName>_<HeaderHash>_<FunctionHash>'
			JsonCallable["UniqueShortName"] = ToJson(UniqueShortNames[CallableIndex]);

			// 4. TargetModule (FString) — the module the generated code is placed in
			JsonCallable["TargetModule"] = ToJson(Settings.TargetModule);

			// 5. LiteralsNamespace (FString) — namespace for literal constants
			JsonCallable["LiteralsNamespace"] = ToJson(UniqueShortNames[CallableIndex] + TEXT("_Literals"));

			// 6. RigVMObjectVersion (int32) — current schema version at generation time
			JsonCallable["RigVMObjectVersion"] = RigVMObjectVersion;

			// 7. IncludePath (FString) - how generated code includes this callable's header
			JsonCallable["IncludePath"] =
				ToJson(GetCallableIncludePath(Callable, UniqueShortNames[CallableIndex]));

			// 8. PromotedVariables (array) - external variables handed in as arguments. Carries
			// the variable's own fields too, so a callsite emitted inside an inline loop can
			// reach them without indexing back into Variables.
			inja::json JsonPromotedVariables = inja::json::array();
			for (const int32 VariableIndex : PromotedVariablesPerCallable[CallableIndex])
			{
				if (!PromotedVariableArgumentNames.IsValidIndex(VariableIndex))
				{
					UE_LOGF(LogRigVMDeveloper, Warning,
						"Callable '%ls' references external variable index %d, which the asset does not declare.",
						*UniqueShortNames[CallableIndex], VariableIndex);
					continue;
				}

				// Copied from the emitted description so an argument can never disagree with
				// the Variables entry the per-asset code reads for the same variable.
				const inja::json& JsonVariable = Json["Variables"][VariableIndex];

				inja::json JsonPromotedVariable = inja::json::object();
				JsonPromotedVariable["VariableIndex"] = VariableIndex;
				JsonPromotedVariable["Name"] = ToJson(PromotedVariableArgumentNames[VariableIndex]);
				JsonPromotedVariable["VariableName"] = JsonVariable["Name"];
				JsonPromotedVariable["OriginalName"] = JsonVariable["OriginalName"];
				JsonPromotedVariable["NativeType"] = JsonVariable["NativeType"];
				JsonPromotedVariables.push_back(JsonPromotedVariable);
			}
			JsonCallable["PromotedVariables"] = JsonPromotedVariables;

			JsonCallables.push_back(JsonCallable);
		}
		Json["Callables"] = JsonCallables;
	}

	// Task 10: Parse Entries
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseEntries", "Parsing Entries..."));
	{
		inja::json JsonEntries = inja::json::array();
		for (int32 EntryIndex = 0; EntryIndex < ByteCode->NumEntries(); EntryIndex++)
		{
			const FRigVMByteCodeEntry& Entry = ByteCode->GetEntry(EntryIndex);
			inja::json JsonEntry = inja::json::object();
			JsonEntry["Name"] = ToJson(Entry.Name.ToString());
			JsonEntry["SanitizedName"] = ToJson(Entry.GetSanitizedName());
			const int32 FirstIndex = Entry.InstructionIndex;
			int32 LastIndex = FirstIndex;
			for (; LastIndex < Instructions.Num(); LastIndex++)
			{
				if (Instructions[LastIndex].OpCode == ERigVMOpCode::Exit)
				{
					break;
				}
			}
			{
				inja::json JsonInstructions = inja::json::array();
				for (int32 InstructionIndex = FirstIndex; InstructionIndex <= LastIndex; InstructionIndex++)
				{
					if (CallableIndexPerInstruction[InstructionIndex] == INDEX_NONE &&
						BlockIndexPerInstruction[InstructionIndex] == INDEX_NONE)
					{
						JsonInstructions.push_back(InstructionIndex);
					}
				}
				JsonEntry["Instructions"] = JsonInstructions;
			}
			JsonEntry["LazyBlocks"] = GetLazyBlocks(FirstIndex, LastIndex, INDEX_NONE, INDEX_NONE);
			JsonEntries.push_back(JsonEntry);
		}
		Json["Entries"] = JsonEntries;
	}

	// Task 11: Parse Instructions
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseInstructions", "Parsing Instructions..."));
	Json["Instructions"] = ToJson(Instructions, 0, Instructions.Num() - 1);

	// Task 12: Parse Lazy Properties
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseLazyProperties", "Parsing Lazy Properties..."));
	{
		inja::json JsonLazyProperties = inja::json::array();
		for (const TTuple<FString,FString>& Pair : LazyProperties)
		{
			inja::json JsonLazyProperty = inja::json::object();
			JsonLazyProperty["Name"] = ToJson(Pair.Get<0>());
			JsonLazyProperty["NativeType"] = ToJson(Pair.Get<1>());
			JsonLazyProperties.push_back(JsonLazyProperty);
		}
		Json["LazyProperties"] = JsonLazyProperties;
	}

	// Task 13: Parse Includes
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseIncludes", "Parsing Includes..."));
	{
		inja::json JsonIncludes = inja::json::array();
		for ( const FString& Include : Includes)
		{
			JsonIncludes.push_back(ToJson(Include));
		}
		Json["CPlusPlusIncludes"] = JsonIncludes;
	}

	// Task 14: Parse Library Dependencies
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "ParseLibraries", "Parsing Library Dependencies..."));
	{
		inja::json JsonLibraries = inja::json::array();
		for ( const FString& Library : Libraries)
		{
			JsonLibraries.push_back(ToJson(Library));
		}
		Json["Libraries"] = JsonLibraries;
	}

	// Task 15: Describe User Defined Types
	// Last, so the descriptors see a fully populated 2D array remap table.
	if (SlowTask.ShouldCancel())
	{
		return;
	}
	SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeConverter", "DescribeUserDefinedTypes", "Describing User Defined Types..."));
	{
		inja::json JsonUserDefinedStructs = inja::json::array();
		for (const UUserDefinedStruct* UserDefinedStruct : UserDefinedStructs)
		{
			// Stop rather than skip: a struct with no nativized struct has no header to include, so carrying
			// on would emit code referencing a type that was never declared. ToJson logged why.
			inja::json JsonUserDefinedType = ToJson(UserDefinedStruct);
			if (JsonUserDefinedType.is_null())
			{
				return;
			}
			JsonUserDefinedStructs.push_back(JsonUserDefinedType);
		}
		// Named per kind, not "UserDefinedTypes": the engine already uses that for the superset of
		// both kinds - see FRigVMUserDefinedTypesInfo, which carries structs and enums.
		Json["UserDefinedStructs"] = JsonUserDefinedStructs;

		inja::json JsonUserDefinedEnums = inja::json::array();
		for (const UUserDefinedEnum* UserDefinedEnum : UserDefinedEnums)
		{
			// Stop rather than skip, as above: a missing nativized enum leaves emitted code naming a
			// type that was never declared. ToJson logged why.
			inja::json JsonUserDefinedEnum = ToJson(UserDefinedEnum);
			if (JsonUserDefinedEnum.is_null())
			{
				return;
			}
			JsonUserDefinedEnums.push_back(JsonUserDefinedEnum);
		}
		Json["UserDefinedEnums"] = JsonUserDefinedEnums;
	}
}

FString FRigVMCodeConverter::GetAssetName() const
{
	check(Json["AssetName"].is_string());
	return FromJson(Json["AssetName"]);
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMGraphVariableDescription& InVariable)
{
	inja::json JsonVariable = inja::json::object();
	
	JsonVariable["Name"] = ToJson(SanitizeName(InVariable.Name.ToString()));
	JsonVariable["OriginalName"] = ToJson(InVariable.Name.ToString());
	if (!InVariable.Category.IsEmpty())
	{
		JsonVariable["Category"] = ToJson(InVariable.Category);
	}
	if (!InVariable.Tooltip.IsEmpty())
	{
		JsonVariable["Tooltip"] = ToJson(InVariable.Tooltip);
	}
	JsonVariable["NativeType"] = ToJson(SanitizeNativeType(InVariable.CPPType));
	// External variable binding compares this against the host's declared type as a string, so it
	// stays canonical even where the C++ type next to it does not.
	JsonVariable["CanonicalType"] = ToJson(InVariable.CPPType.Replace(TEXT(" "), TEXT("")));
	if (InVariable.CPPTypeObject)
	{
		JsonVariable["NativePath"] = GetNativePath(InVariable.CPPTypeObject);
		if (!ProcessDependency(InVariable.CPPTypeObject))
		{
			return nullptr;
		}
	}
	JsonVariable["IsPublic"] = InVariable.bPublic;
	JsonVariable["ExposedOnSpawn"] = InVariable.bExposedOnSpawn;
	JsonVariable["ExposeToCinematics"] = InVariable.bExposeToCinematics;
	JsonVariable["DefaultValue"] = ToJson(InVariable.DefaultValue);
	
	return JsonVariable;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMFunction* InFunction)
{
	inja::json JsonFunction = inja::json::object();

	int32 FunctionIndex;
	if (const int32* ExistingFunctionIndex = FunctionIndexMap.Find(InFunction))
	{
		FunctionIndex = *ExistingFunctionIndex;
	}
	else
	{
		FunctionIndex = FunctionIndexMap.Num();
		FunctionIndexMap.Add(InFunction, FunctionIndex);
	}

	JsonFunction["Index"] = FunctionIndex;
	JsonFunction["Name"] = ToJson(InFunction->Name);

	if (!ProcessDependency(InFunction->Struct))
	{
		return nullptr;
	}
	
	if (InFunction->Factory)
	{
		if (!ProcessDependency(InFunction->Factory->GetScriptStruct()))
		{
			return nullptr;
		}
		JsonFunction["NativeType"] = ToJson(SanitizeNativeType(InFunction->Factory->GetScriptStruct()->GetStructCPPName()));
		JsonFunction["NativePath"] = GetNativePath(InFunction->Factory->GetScriptStruct());
		JsonFunction["IsDispatch"] = true;
		FString FactoryName = InFunction->Factory->GetFactoryName().ToString();
		JsonFunction["FactoryName"] = ToJson(FactoryName);
		FactoryName.RemoveFromStart(FRigVMDispatchFactory::DispatchPrefix);
		JsonFunction["DispatchName"] = ToJson(FString::Printf(TEXT("Invoke_%s_%03d"), *FactoryName, InFunction->Index));
	}
	else
	{
		if (!ensureMsgf(InFunction->Struct, TEXT("FRigVMCodeConverter: Function '%s' has no Struct"), *InFunction->Name))
		{
			bHasError = true;
			return nullptr;
		}
		JsonFunction["NativeType"] = ToJson(SanitizeNativeType(InFunction->Struct->GetStructCPPName()));
		JsonFunction["NativePath"] = GetNativePath(InFunction->Struct);
		JsonFunction["Method"] = ToJson(InFunction->GetMethodName());
		JsonFunction["IsDispatch"] = false;
	}

	{
		inja::json JsonArguments = inja::json::array();
#if WITH_EDITOR
		// An argument that is hidden and not a singleton is backed by an array register, one element
		// per slice, and the dispatch reads it back through that array - so the property describing
		// its handle has to be the array rather than the element type. Only the template records
		// that direction; FRigVMFunctionArgument distinguishes nothing but input from output.
		TSet<FName> SlicedArgumentNames;
		if (InFunction->Factory)
		{
			// Asking the factory rather than the function: a synthesized permutation carries no
			// owning registry, which FRigVMFunction::GetTemplate asserts on. Directions are the
			// same across permutations, so the factory's template answers for all of them.
			if (const FRigVMTemplate* Template = InFunction->Factory->GetTemplate())
			{
				for (int32 TemplateArgumentIndex = 0; TemplateArgumentIndex < Template->NumArguments(); TemplateArgumentIndex++)
				{
					const FRigVMTemplateArgument* TemplateArgument = Template->GetArgument(TemplateArgumentIndex);
					if (TemplateArgument->GetDirection() == ERigVMPinDirection::Hidden &&
						!InFunction->Factory->HasArgumentMetaData(TemplateArgument->GetName(), FRigVMStruct::SingletonMetaName))
					{
						SlicedArgumentNames.Add(TemplateArgument->GetName());
					}
				}
			}
		}
#endif
		for (int32 ArgumentIndex = 0; ArgumentIndex < InFunction->Arguments.Num(); ++ArgumentIndex)
		{
			const FRigVMFunctionArgument& Argument = InFunction->Arguments[ArgumentIndex];
			
			inja::json JsonArgument = inja::json::object();
			JsonArgument["Name"] = ToJson(SanitizeName(Argument.Name));
			JsonArgument["NativeType"] = ToJson(SanitizeNativeType(Argument.Type));
			if (RigVMTypeUtils::IsArrayType(Argument.Type))
			{
				JsonArgument["BaseNativeType"] = ToJson(SanitizeNativeType(RigVMTypeUtils::BaseTypeFromArrayType(Argument.Type)));
			}
			else
			{
				JsonArgument["BaseNativeType"] = JsonArgument["NativeType"];
			}
			JsonArgument["Direction"] = ToJson<ERigVMPinDirection>(static_cast<int64>(Argument.Direction));

#if WITH_EDITOR
			const bool bIsFixedSizeArray = InFunction->IsFixedSizeArray(Argument.Name);
			JsonArgument["IsFixedSizeArray"] = bIsFixedSizeArray;
			
			const bool bIsLazyValue = InFunction->IsLazyValue(Argument.Name);
			JsonArgument["IsLazyValue"] = bIsLazyValue;
			if (bIsLazyValue)
			{
				LazyFunctionArguments.Add({InFunction->Index, ArgumentIndex});
			}

			JsonArgument["IsSliced"] = SlicedArgumentNames.Contains(Argument.Name);
#endif
			JsonArguments.push_back(JsonArgument);
		}
		JsonFunction["Arguments"] = JsonArguments;
	}

	return JsonFunction;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMBranchInfo& InBlock)
{
	check(ByteCode);

	inja::json JsonBlock = inja::json::object();
	JsonBlock["Index"] = InBlock.Index;
	if (!InBlock.Label.IsNone())
	{
		JsonBlock["Name"] = ToJson(InBlock.Label);
	}
	JsonBlock["BaseInstruction"] = InBlock.InstructionIndex;
	JsonBlock["FirstInstruction"] = InBlock.FirstInstruction;
	JsonBlock["LastInstruction"] = InBlock.LastInstruction;
	JsonBlock["ArgumentIndex"] = InBlock.ArgumentIndex;

	if (Instructions.IsValidIndex(InBlock.InstructionIndex))
	{
		if (Instructions[InBlock.InstructionIndex].OpCode == ERigVMOpCode::RunInstructions)
		{
			JsonBlock["NeedsToCheckExecuteState"] = true; 
		}
	}

	int32 BlockCallableIndex = INDEX_NONE;
	if (InBlock.Label != FRigVMStruct::ControlFlowCompletedName)
	{
		for (int32 CallableIndex = 0; CallableIndex < ByteCode->NumCallables(); ++CallableIndex)
		{
			const FRigVMCallableInfo* Callable = ByteCode->GetCallable(CallableIndex);
			if (Callable->FirstInstruction <= InBlock.FirstInstruction && Callable->LastInstruction >= InBlock.LastInstruction)
			{
				BlockCallableIndex = Callable->Index;
				break;
			}
		}
	}
	JsonBlock["CallableIndex"] = BlockCallableIndex;

	{
		inja::json JsonInstructions = inja::json::array();
		if (InBlock.InstructionIndex != InBlock.FirstInstruction)
		{
			for (int32 InstructionIndex = InBlock.FirstInstruction; InstructionIndex <= FMath::Max(InBlock.FirstInstruction, InBlock.LastInstruction); InstructionIndex++)
			{
				JsonInstructions.push_back(InstructionIndex);
			}
		}
		JsonBlock["Instructions"] = JsonInstructions;
		if (InBlock.Label == FRigVMStruct::ControlFlowCompletedName)
		{
			JsonBlock["LazyBlocks"] = inja::json::array();
		}
		else
		{
			JsonBlock["LazyBlocks"] = GetLazyBlocks(InBlock.FirstInstruction, FMath::Max(InBlock.FirstInstruction, InBlock.LastInstruction), BlockCallableIndex, InBlock.Index);
		}
	}

	return JsonBlock;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMPredicateBranch& InPredicateBranch)
{
	check(ByteCode);

	inja::json JsonBranch = inja::json::object();
	JsonBranch["Block"] = ToJson(InPredicateBranch.BranchInfo);
	return JsonBranch;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMCallableInfo* InCallable)
{
	check(ByteCode);

	inja::json JsonCallable = inja::json::object();
	JsonCallable["Index"] = InCallable->Index;
	JsonCallable["FunctionHash"] = InCallable->FunctionHash;
	JsonCallable["Name"] = ToJson(InCallable->Name);
	FString ShortName = InCallable->Name.ToString();
	FString FunctionName;
	if (ShortName.Split(TEXT(":"), nullptr, &FunctionName, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
	{
		ShortName = FunctionName;
	}
	JsonCallable["ShortName"] = ToJson(SanitizeName(ShortName));
	JsonCallable["FirstInstruction"] = InCallable->FirstInstruction;
	JsonCallable["LastInstruction"] = InCallable->LastInstruction;

	inja::json JsonArguments = inja::json::array();
	for (int32 ArgumentIndex = 0; ArgumentIndex < InCallable->Arguments.Num(); ArgumentIndex++)
	{
		const FRigVMCallableArgument& Argument = InCallable->Arguments[ArgumentIndex];
		JsonArguments.push_back(ToJson(Argument));
	}
	JsonCallable["Arguments"] = JsonArguments;

	{
		inja::json JsonInstructions = inja::json::array();
		for (int32 InstructionIndex = InCallable->FirstInstruction; InstructionIndex <= InCallable->LastInstruction; InstructionIndex++)
		{
			if (BlockIndexPerInstruction[InstructionIndex] == -1)
			{
				JsonInstructions.push_back(InstructionIndex);
			}
		}
		JsonCallable["Instructions"] = JsonInstructions;

		// Every Invoke Callable this callable owns, straight from the instruction to callable map.
		// Callable ranges are disjoint, so this is duplicate free by construction - unlike unioning
		// the blockless instructions above with the instructions of each block, where a block's
		// range covers the blocks nested inside it and a nested callsite comes back once per
		// enclosing block. Emitting a work member per entry, that produced a redefinition.
		inja::json JsonInvokeCallableInstructions = inja::json::array();
		for (int32 InstructionIndex = InCallable->FirstInstruction; InstructionIndex <= InCallable->LastInstruction; InstructionIndex++)
		{
			if (CallableIndexPerInstruction[InstructionIndex] == InCallable->Index &&
				Instructions[InstructionIndex].OpCode == ERigVMOpCode::InvokeCallable)
			{
				JsonInvokeCallableInstructions.push_back(InstructionIndex);
			}
		}
		JsonCallable["InvokeCallableInstructions"] = JsonInvokeCallableInstructions;

		JsonCallable["LazyBlocks"] = GetLazyBlocks(InCallable->FirstInstruction, InCallable->LastInstruction, InCallable->Index, INDEX_NONE);
	}
	
	return JsonCallable;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMCallableArgument& InCallableArgument)
{
	inja::json JsonArgument = inja::json::object();
	JsonArgument["Name"] = ToJson(SanitizeName(InCallableArgument.Name.ToString()));
	JsonArgument["NativeType"] = ToJson(SanitizeNativeType(InCallableArgument.TypeString));
	JsonArgument["IsInput"] = !InCallableArgument.IsOutput(); // we have to do this to treat IO as Outputs
	JsonArgument["Direction"] = ToJson<ERigVMPinDirection>(static_cast<int64>(InCallableArgument.Direction));
	JsonArgument["Operand"] = ToJson(InCallableArgument.InterfaceOperand, InCallableArgument.Direction, INDEX_NONE);
	return JsonArgument;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMInstructionArray& InInstructions, int32 InFirstIndex, int32 InLastIndex)
{
	check(ByteCode);
	inja::json JsonInstructions = inja::json::array();
	for (int32 Index = InFirstIndex; Index <= InLastIndex; Index++)
	{
		inja::json JsonInstruction = ToJson(InInstructions[Index]);
		JsonInstruction["BlockIndex"] = BlockIndexPerInstruction[Index];
		const int32& CallableIndex = CallableIndexPerInstruction[Index];
		JsonInstruction["CallableIndex"] = CallableIndex;
		if (CallableIndex != INDEX_NONE)
		{
			if (const FRigVMCallableInfo* Callable = ByteCode->GetCallable(CallableIndex))
			{
				if (Callable->FirstInstruction == Index)
				{
					JsonInstruction["FirstInstructionInCallable"] = true;
				}
			}
		}
		JsonInstructions.push_back(JsonInstruction);
	}
	return JsonInstructions;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMInstruction& InInstruction)
{
	check(ByteCode);
	inja::json JsonInstruction = inja::json::object();
	JsonInstruction["Index"] = InInstruction.Index;
	JsonInstruction["Type"] = ToJson<ERigVMOpCode>((int64)InInstruction.OpCode);

	const FRigVMFunction* Function = nullptr;
	TArray<ERigVMPinDirection> Directions;
	bool bSkipOperands = false;

	switch (InInstruction.OpCode)
	{
		case ERigVMOpCode::Zero:
		case ERigVMOpCode::BoolFalse:
		case ERigVMOpCode::BoolTrue:
		case ERigVMOpCode::Increment:
		case ERigVMOpCode::Decrement:
		case ERigVMOpCode::Equals:
		case ERigVMOpCode::NotEquals:
		case ERigVMOpCode::Exit:
		case ERigVMOpCode::BeginBlock:
		case ERigVMOpCode::EndBlock:
		case ERigVMOpCode::ArrayReset:
		case ERigVMOpCode::ArrayGetNum:
		case ERigVMOpCode::ArraySetNum:
		case ERigVMOpCode::ArrayGetAtIndex:
		case ERigVMOpCode::ArraySetAtIndex:
		case ERigVMOpCode::ArrayAdd:
		case ERigVMOpCode::ArrayInsert:
		case ERigVMOpCode::ArrayRemove:
		case ERigVMOpCode::ArrayFind:
		case ERigVMOpCode::ArrayAppend:
		case ERigVMOpCode::ArrayClone:
		case ERigVMOpCode::ArrayIterator:
		case ERigVMOpCode::ArrayUnion:
		case ERigVMOpCode::ArrayDifference:
		case ERigVMOpCode::ArrayIntersection:
		case ERigVMOpCode::ArrayReverse:
		case ERigVMOpCode::Copy:
		{
			// some instructions don't need any additional info
			break;
		}
		case ERigVMOpCode::Execute:
		{
			const FRigVMExecuteOp& Op = ByteCode->GetOpAt<FRigVMExecuteOp>(InInstruction);
			Function = SourceFunctions[Op.CallableIndex];

			if (const TSharedPtr<FRigVMFunction>* CustomFunctionPtr = InstructionToCustomFunction.Find(InInstruction.Index))
			{
				Function = CustomFunctionPtr->Get();
			}

			const int32 FunctionIndex = FunctionIndexMap.FindChecked(Function);
			JsonInstruction["FunctionIndex"] = FunctionIndex;

#if WITH_EDITOR
			Directions.Reserve(Function->Arguments.Num());
			for (const FRigVMFunctionArgument& Argument : Function->Arguments)
			{
				bool bInput = false, bVisible = false, bOutput = false, bHidden = false, bSingleton = false;
				if (Function->Factory)
				{
					bInput = Function->Factory->HasArgumentMetaData(Argument.Name, FRigVMStruct::InputMetaName);
					bVisible = Function->Factory->HasArgumentMetaData(Argument.Name, FRigVMStruct::VisibleMetaName);
					bOutput = Function->Factory->HasArgumentMetaData(Argument.Name, FRigVMStruct::OutputMetaName);
					bHidden = Function->Factory->HasArgumentMetaData(Argument.Name, FRigVMStruct::HiddenMetaName) && (!bInput && !bVisible && !bOutput);
					bSingleton = Function->Factory->HasArgumentMetaData(Argument.Name, FRigVMStruct::SingletonMetaName);
				}
				else
				{
					if (Function->Struct)
					{
						const FProperty* Property = Function->Struct->FindPropertyByName(Argument.Name);
					 	bInput = Property->HasMetaData(FRigVMStruct::InputMetaName);
					 	bVisible = Property->HasMetaData(FRigVMStruct::VisibleMetaName);
					 	bOutput = Property->HasMetaData(FRigVMStruct::OutputMetaName);
					 	bHidden = Property->HasMetaData(FRigVMStruct::HiddenMetaName) || (!bInput && !bVisible && !bOutput);
					 	bSingleton = Property->HasMetaData(FRigVMStruct::SingletonMetaName);
					}
				}

				if (bVisible)
				{
					Directions.Add(ERigVMPinDirection::Visible);
				}
				else if (bInput && !bOutput)
				{
					Directions.Add(ERigVMPinDirection::Input);
				}
				else if (bInput && bOutput)
				{
					Directions.Add(ERigVMPinDirection::IO);
				}
				else if (!bInput && bOutput)
				{
					Directions.Add(ERigVMPinDirection::Output);
				}
				else if (bHidden && !bSingleton)
				{
					Directions.Add(ERigVMPinDirection::Hidden);
				}
				else
				{
					Directions.Add(ERigVMPinDirection::Invalid);
				}
			}

			if (Function->Factory == nullptr && Function->Struct != nullptr)
			{
				const FStructOnScope StructOnScope(Function->Struct);
				const FRigVMStruct* StructInstance = (const FRigVMStruct*)StructOnScope.GetStructMemory();
				if (StructInstance->IsControlFlowNode())
				{
					JsonInstruction["IsControlFlowNode"] = StructInstance->IsControlFlowNode();
				}
			}
			if (Function->Factory)
			{
				FRigVMDispatchContext DispatchContext;
				FRigVMTemplateTypeMap TypeMap;
				JsonInstruction["IsControlFlowNode"] = Function->Factory->IsControlFlowDispatch(DispatchContext, TypeMap);
			}
#endif
			break;
		}
		case ERigVMOpCode::JumpForward:
		case ERigVMOpCode::JumpBackward:
		{
			const FRigVMJumpOp& Op = ByteCode->GetOpAt<FRigVMJumpOp>(InInstruction);
			JsonInstruction["TargetOffset"] = Op.InstructionIndex;
			JsonInstruction["TargetIndex"] = FRigVMJumpOp::GetTargetInstruction(InInstruction.OpCode, InInstruction.Index, Op.InstructionIndex);
			break;
		}
		case ERigVMOpCode::InvokeEntry:
		{
			const FRigVMInvokeEntryOp& Op = ByteCode->GetOpAt<FRigVMInvokeEntryOp>(InInstruction);
			JsonInstruction["Entry"] = ToJson(Op.EntryName);
			break;
		}
		case ERigVMOpCode::JumpToBranch:
		{
			const FRigVMJumpToBranchOp& Op = ByteCode->GetOpAt<FRigVMJumpToBranchOp>(InInstruction);
			{
				inja::json JsonBlocks = inja::json::array();
				for (int32 BlockIndex = Op.FirstBranchInfoIndex; BlockIndex < Blocks.Num(); BlockIndex++)
				{
					const FRigVMBranchInfo& Block = Blocks[BlockIndex];
					if (Block.InstructionIndex != InInstruction.Index)
					{
						break;
					}
					JsonBlocks.push_back(ToJson(Block));
				}
				JsonInstruction["Blocks"] = JsonBlocks;
			}
			break;
		}
		case ERigVMOpCode::RunInstructions:
		{
			bSkipOperands = true;
				
			const FRigVMRunInstructionsOp& Op = ByteCode->GetOpAt<FRigVMRunInstructionsOp>(InInstruction);
			if (Op.StartInstruction > Op.EndInstruction)
			{
				break;
			}
			const int32 BlockIndex = RunInstructionBranches.FindChecked({Op.StartInstruction, Op.EndInstruction});
			JsonInstruction["Block"] = ToJson(Blocks[BlockIndex]);
			break;
		}
		case ERigVMOpCode::SetupTraits:
		{
			checkNoEntry(); // not yet implemented
			break;
		}
		case ERigVMOpCode::InvokeCallable:
		{
			const FRigVMInvokeCallableOp& Op = ByteCode->GetOpAt<FRigVMInvokeCallableOp>(InInstruction);
			const FRigVMCallableInfo* Callable = ByteCode->GetCallable(Op.CallableIndex);
			JsonInstruction["CallableIndexToInvoke"] = Callable->Index;

			Directions.Reserve(Callable->Arguments.Num());
			for (const FRigVMCallableArgument& Argument : Callable->Arguments)
			{
				Directions.Add(Argument.Direction);
			}
			break;
		}
		case ERigVMOpCode::ChangeType: // not used by the compiler
		case ERigVMOpCode::JumpAbsolute: // not used by the compiler
		case ERigVMOpCode::JumpAbsoluteIf: // not used by the compiler
		case ERigVMOpCode::JumpForwardIf: // not used by the compiler
		case ERigVMOpCode::JumpBackwardIf: // not used by the compiler
		default:
		{
			// unsupported opcodes 
			checkNoEntry();
			break;
		}
	}

	if (bSkipOperands)
	{
		JsonInstruction["Operands"] = inja::json::array();
	}
	else
	{
		const FRigVMOperandArray& Operands = ByteCode->GetOperandsForOp(InInstruction);
		
		if (Directions.IsEmpty())
		{
			Directions.Reserve(Operands.Num());
			for (int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
			{
				Directions.Add(ERigVMPinDirection::Output);
			}
		}

		TSharedPtr<FRigVMRegistryReadLock> ReadLock;
		FRigVMRegistryHandle* Registry = nullptr;
		// A function's compilation data carries no registry, so there is no VM here to ask; the
		// global registry already covers that case and is a superset of any localized one.
		if (VM && VM->LocalizedRegistry.IsValid())
		{
			Registry = &VM->LocalizedRegistry->GetHandle_NoLock();
		}
		else
		{
			ReadLock = MakeShared<FRigVMRegistryReadLock>();
			Registry = ReadLock.Get();
		}

		inja::json JsonOperands = inja::json::array();
		for (int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
		{
			const ERigVMPinDirection Direction = Directions.IsValidIndex(OperandIndex) ? Directions[OperandIndex] : ERigVMPinDirection::IO;
			inja::json JsonOperand = ToJson(Operands[OperandIndex], Direction, InInstruction.Index);
			if (Function)
			{
				int32 ArgumentIndex = OperandIndex;
				if (Function->Factory)
				{
					const FName ArgumentName = Function->Factory->GetArgumentNameForOperandIndex(OperandIndex, Operands.Num(), *Registry);
					ArgumentIndex = Function->GetArgumentIndex(ArgumentName);
					if (ArgumentIndex == INDEX_NONE)
					{
						const FString ArgumentNameString = ArgumentName.ToString();
						FString ArgumentNamePrefix, ArgumentNameSuffix;
						if (ArgumentNameString.Split(TEXT("_"), &ArgumentNamePrefix, &ArgumentNameSuffix, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
						{
							ArgumentIndex = Function->GetArgumentIndex(*ArgumentNamePrefix);
							if (ArgumentIndex != INDEX_NONE)
							{
								if (ArgumentNameSuffix.IsNumeric())
								{
									JsonOperand["FixedArrayIndex"] = FCString::Atoi(*ArgumentNameSuffix);
								}
								else
								{
									JsonOperand["FixedArrayLabel"] = ToJson(ArgumentNameSuffix);
								}
							}
						}
					}
					JsonOperand["ArgumentIndex"] = ArgumentIndex;
				}

				if (LazyFunctionArguments.Contains({Function->Index, ArgumentIndex}))
				{
					if (const FRigVMBranchInfo* LazyBlock = ByteCode->FindBranch(InInstruction.Index, OperandIndex))
					{
						JsonOperand["BlockIndex"] = LazyBlock->Index;
						JsonOperand["LazyValueName"] = ToJson(FString::Printf(TEXT("%s_%d_%d"), *LazyBlock->Label.ToString(), InInstruction.Index, OperandIndex));
					}
				}
			}
			JsonOperands.push_back(JsonOperand);
		}
		JsonInstruction["Operands"] = JsonOperands;
	}
	
	return JsonInstruction;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMMemoryStorageStruct& InMemoryStorageStruct)
{
	inja::json JsonMemory = inja::json::object();
	inja::json JsonProperties = inja::json::array();
	inja::json JsonPropertyPaths = inja::json::array();
	inja::json JsonPropertyOrder = inja::json::array();
	const int32 MemoryTypeIndex = (int32)InMemoryStorageStruct.GetMemoryType();

	TArray<TTuple<int32,const FProperty*>> PropertiesBySize;

	// A memory storage with no properties never initializes its bag, so null means empty, not broken.
	// The object still has to be emitted, or the templates read a null where they expect arrays.
	if (const UPropertyBag* PropertyBag = InMemoryStorageStruct.GetPropertyBagStruct())
	{
		const TConstArrayView<FPropertyBagPropertyDesc> Descriptions = PropertyBag->GetPropertyDescs();
		PropertiesBySize.Reserve(Descriptions.Num());

		for (int32 DescriptionIndex = 0; DescriptionIndex < Descriptions.Num(); DescriptionIndex++)
		{
			const FPropertyBagPropertyDesc& Description = Descriptions[DescriptionIndex];
			const FProperty* Property = PropertyBag->FindPropertyByName(Description.Name);
			check(Property);

			// skip forwarded memory handles and execute states
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				if (StructProperty->Struct == FRigVMForwardedMemoryHandle::StaticStruct())
				{
					continue;
				}
				if (StructProperty->Struct == FRigVMInstructionSetExecuteState::StaticStruct())
				{
					continue;
				}
			}
			const FString DefaultValue = InMemoryStorageStruct.GetDataAsStringByNameSafe(Description.Name);
			JsonProperties.push_back(ToJson(ERigVMPinDirection::Invalid, Property, DefaultValue, MemoryTypeIndex));
			const int32 NewPropertyIndex = PropertiesBySize.Num();
			PropertiesBySize.Emplace(NewPropertyIndex, Property);
			PropertyMap.Add({MemoryTypeIndex, DescriptionIndex}, NewPropertyIndex);
		}
	}

	{
		Algo::Sort(PropertiesBySize, [](const TTuple<int32,const FProperty*>& A, const TTuple<int32,const FProperty*>& B) -> bool
		{
			return A.Get<1>()->GetSize() > B.Get<1>()->GetSize();
		});

		for (const TTuple<int32,const FProperty*>& Pair : PropertiesBySize)
		{
			JsonPropertyOrder.push_back(Pair.Get<0>());
		}
	}

	JsonMemory["Type"] = ToJson<ERigVMMemoryType>((int64)InMemoryStorageStruct.GetMemoryType());
	JsonMemory["Hash"] = InMemoryStorageStruct.GetMemoryHash();
	JsonMemory["Properties"] = JsonProperties;
	JsonMemory["PropertyOrder"] = JsonPropertyOrder;

	return JsonMemory;
}

FString FRigVMCodeConverter::GetNativizedTypeName(const UUserDefinedStruct* InUserDefinedStruct) const
{
	return FString::Printf(TEXT("F%s_%s_%s_Nativized"),
		*SanitizeName(Settings.TargetModule),
		*SanitizeName(InUserDefinedStruct->GetName()),
		*InUserDefinedStruct->GetCustomGuid().ToString());
}

FString FRigVMCodeConverter::GetNativizedHeaderBaseName(const UUserDefinedStruct* InUserDefinedStruct) const
{
	// Chops the leading F so the header is named for the type it declares.
	return GetNativizedTypeName(InUserDefinedStruct).RightChop(1);
}

FString FRigVMCodeConverter::GetNativizedTypeName(const UUserDefinedEnum* InUserDefinedEnum) const
{
	// The hash is the one CPPTypeFromEnum builds the canonical name from, so the two names stay
	// recognizably paired. Enums have no equivalent of the struct's custom GUID.
	return FString::Printf(TEXT("E%s_%s_%08x_Nativized"),
		*SanitizeName(Settings.TargetModule),
		*SanitizeName(InUserDefinedEnum->GetName()),
		GetTypeHash(InUserDefinedEnum->GetPathName()));
}

FString FRigVMCodeConverter::GetNativizedHeaderBaseName(const UUserDefinedEnum* InUserDefinedEnum) const
{
	// Unlike a struct the E is kept: an enum's reflected name includes its prefix.
	return GetNativizedTypeName(InUserDefinedEnum);
}

FString FRigVMCodeConverter::GetUnderlyingTypeName(const UEnum* InEnum)
{
	// Read from the asset rather than assumed: it decides the nativized enum's size, and so whether
	// a struct embedding it lays out correctly. Serialized since FFortniteMainBranchObjectVersion::
	// EnumUnderlyingType, and FEnumEditorUtils authors every user defined enum as uint8.
	switch (InEnum->GetUnderlyingType())
	{
	case UEnum::EUnderlyingType::int8:   return TEXT("int8");
	case UEnum::EUnderlyingType::int16:  return TEXT("int16");
	case UEnum::EUnderlyingType::int32:  return TEXT("int32");
	case UEnum::EUnderlyingType::int64:  return TEXT("int64");
	case UEnum::EUnderlyingType::uint8:  return TEXT("uint8");
	case UEnum::EUnderlyingType::uint16: return TEXT("uint16");
	case UEnum::EUnderlyingType::uint32: return TEXT("uint32");
	case UEnum::EUnderlyingType::uint64: return TEXT("uint64");
	}
	return TEXT("uint8");
}

inja::json FRigVMCodeConverter::ToJson(const UUserDefinedStruct* InUserDefinedStruct)
{
	TArray<const FProperty*> Fields;
	for (TFieldIterator<const FProperty> FieldIt(InUserDefinedStruct); FieldIt; ++FieldIt)
	{
		Fields.Add(*FieldIt);
	}

	// A user defined struct links its properties in reverse of the authored order, so sort by
	// offset: the compiler packs the nativized struct in declaration order, and that has to be memory order.
	Algo::SortBy(Fields, [](const FProperty* Field) -> int32
	{
		return Field->GetOffset_ForInternal();
	});

	inja::json JsonFields = inja::json::array();
	TArray<const UUserDefinedStruct*> NestedStructs;
	TArray<const UUserDefinedEnum*> NestedEnums;
	for (const FProperty* Field : Fields)
	{
		// A field we cannot declare would shift every offset after it, and the nativized struct is used
		// through a reinterpret cast, so refuse instead of emitting a silently wrong layout.
		if (CastField<FMapProperty>(Field) || CastField<FSetProperty>(Field) ||
			CastField<FDelegateProperty>(Field) || CastField<FMulticastDelegateProperty>(Field) ||
			CastField<FInterfaceProperty>(Field) || CastField<FFieldPathProperty>(Field))
		{
			UE_LOGF(LogRigVMDeveloper, Error, "Cannot nativize field '%ls' of user defined struct '%ls': unsupported property type '%ls'.",
				*Field->GetName(), *InUserDefinedStruct->GetPathName(), *Field->GetClass()->GetName());
			bHasError = true;
			return nullptr;
		}

		// UHT compiles each generated header in a translation unit holding only that header, so a
		// nested nativized struct has to be declared here rather than through the including file's order.
		const FProperty* ValueField = Field;
		while (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(ValueField))
		{
			ValueField = ArrayProperty->Inner;
		}

		if (const FStructProperty* StructProperty = CastField<FStructProperty>(ValueField))
		{
			if (const UUserDefinedStruct* NestedStruct = Cast<UUserDefinedStruct>(StructProperty->Struct))
			{
				NestedStructs.AddUnique(NestedStruct);
			}
		}
		else if (const UUserDefinedEnum* NestedEnum = Cast<UUserDefinedEnum>(GetEnumForProperty(ValueField)))
		{
			NestedEnums.AddUnique(NestedEnum);
		}

		// Not GetCanonicalTypeForProperty, which the layout check cannot reach from the runtime module:
		// the two agree on user defined types but not on native byte enums, and a check comparing
		// against itself can never disagree with the runtime over which of them is right.
		FName FieldType = NAME_None;
		UObject* FieldTypeObject = nullptr;
		RigVMPropertyUtils::GetTypeFromProperty(Field, FieldType, FieldTypeObject);

		inja::json JsonField = inja::json::object();
		JsonField["Name"] = ToJson(Field->GetName());
		JsonField["AuthoredName"] = ToJson(InUserDefinedStruct->GetAuthoredNameForField(Field));
		JsonField["NativeType"] = ToJson(SanitizeNativeType(GetCanonicalTypeForProperty(Field)));
		JsonField["CanonicalType"] = ToJson(FieldType.ToString());
		JsonFields.push_back(JsonField);
	}

	const FString CanonicalTypeName = RigVMTypeUtils::GetUniqueStructTypeName(InUserDefinedStruct);

	inja::json JsonDependencies = inja::json::array();
	for (const UUserDefinedStruct* NestedStruct : NestedStructs)
	{
		JsonDependencies.push_back(ToJson(GetNativizedHeaderBaseName(NestedStruct)));
	}
	for (const UUserDefinedEnum* NestedEnum : NestedEnums)
	{
		JsonDependencies.push_back(ToJson(GetNativizedHeaderBaseName(NestedEnum)));
	}

	inja::json JsonUserDefinedType = inja::json::object();
	JsonUserDefinedType["TypeName"] = ToJson(GetNativizedTypeName(InUserDefinedStruct));
	// The layout check resolves the asset by its canonical name, so the two must stay distinct
	// strings - see the self resolution guard in ValidateUserDefinedStructLayout.
	JsonUserDefinedType["CanonicalTypeName"] = ToJson(CanonicalTypeName);
	JsonUserDefinedType["HeaderBaseName"] = ToJson(GetNativizedHeaderBaseName(InUserDefinedStruct));
	JsonUserDefinedType["NativePath"] = GetNativePath(InUserDefinedStruct);
	JsonUserDefinedType["Dependencies"] = JsonDependencies;
	JsonUserDefinedType["Fields"] = JsonFields;
	return JsonUserDefinedType;
}

inja::json FRigVMCodeConverter::ToJson(const UUserDefinedEnum* InUserDefinedEnum)
{
	inja::json JsonEnumerators = inja::json::array();
	for (int32 Index = 0; Index < InUserDefinedEnum->NumEnums(); Index++)
	{
		const FString RawName = InUserDefinedEnum->GetNameStringByIndex(Index);

		// Every user defined enum carries a trailing _MAX it does not let the author edit. Emitting it
		// would put engine bookkeeping in the generated type, and UHT provides its own.
		if (RawName.EndsWith(TEXT("_MAX"), ESearchCase::CaseSensitive))
		{
			continue;
		}

		// The raw name is emitted verbatim because ExportText prints an enum by name, so renaming it
		// would make a nativized rig log differently than the bytecode one for identical data.
		if (SanitizeName(RawName) != RawName)
		{
			UE_LOGF(LogRigVMDeveloper, Error, "Cannot nativize enumerator '%ls' of user defined enum '%ls': the name is not a valid C++ identifier, and changing it would stop values round tripping as text.",
				*RawName, *InUserDefinedEnum->GetPathName());
			bHasError = true;
			return nullptr;
		}

		inja::json JsonEnumerator = inja::json::object();
		JsonEnumerator["Name"] = ToJson(RawName);
		JsonEnumerator["AuthoredName"] = ToJson(InUserDefinedEnum->GetAuthoredNameStringByIndex(Index));
		JsonEnumerator["Value"] = InUserDefinedEnum->GetValueByIndex(Index);
		JsonEnumerators.push_back(JsonEnumerator);
	}

	inja::json JsonUserDefinedEnum = inja::json::object();
	JsonUserDefinedEnum["TypeName"] = ToJson(GetNativizedTypeName(InUserDefinedEnum));
	// The layout check resolves the asset by its canonical name, so the two must stay distinct
	// strings - see the self resolution guard in ValidateUserDefinedEnumLayout.
	JsonUserDefinedEnum["CanonicalTypeName"] = ToJson(RigVMTypeUtils::CPPTypeFromEnum(InUserDefinedEnum));
	JsonUserDefinedEnum["HeaderBaseName"] = ToJson(GetNativizedHeaderBaseName(InUserDefinedEnum));
	JsonUserDefinedEnum["NativePath"] = GetNativePath(InUserDefinedEnum);
	JsonUserDefinedEnum["UnderlyingType"] = ToJson(GetUnderlyingTypeName(InUserDefinedEnum));
	JsonUserDefinedEnum["Enumerators"] = JsonEnumerators;
	return JsonUserDefinedEnum;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMPropertyPath& InPropertyPath)
{
	inja::json JsonPropertyPath = inja::json::object();
	JsonPropertyPath["Name"] = ToJson(InPropertyPath.GetName());
	{
		// Not GetHeadCPPType: that reports a user defined struct by asset name, but the segment
		// types below and the emitted Resolve_ signatures have to agree on one name space.
		FString ParentNativeType;
		if (!InPropertyPath.GetSegments().IsEmpty())
		{
			const FRigVMPropertyPathSegment& HeadSegment = InPropertyPath.GetSegments()[0];
			if (HeadSegment.Type == ERigVMPropertyPathSegmentType::StructMember)
			{
				const UScriptStruct* OwnerStruct = Cast<UScriptStruct>(HeadSegment.Property->GetOwnerStruct());
				check(OwnerStruct);
				ParentNativeType = RigVMTypeUtils::GetUniqueStructTypeName(OwnerStruct);
			}
			else
			{
				ParentNativeType = GetCanonicalTypeForProperty(HeadSegment.Property);
			}
		}

		inja::json JsonSegments = inja::json::array();
		for (const FRigVMPropertyPathSegment& Segment : InPropertyPath.GetSegments())
		{
			inja::json JsonSegment = inja::json::object();

			const FProperty* SegmentProperty = Segment.Property;
			
			switch (Segment.Type)
			{
				case ERigVMPropertyPathSegmentType::ArrayElement:
				{
					if (const FArrayProperty* ArrayProperty = CastFieldChecked<FArrayProperty>(SegmentProperty))
					{
						SegmentProperty = ArrayProperty->Inner;
					}
						
					JsonSegment["Index"] = Segment.Index;
					JsonSegment["Type"] = ToJson(FString(TEXT("Array Element")));
					break;
				}
				case ERigVMPropertyPathSegmentType::StructMember:
				{
					JsonSegment["Name"] = ToJson(Segment.Name);
					JsonSegment["Type"] = ToJson(FString(TEXT("Struct Member")));
					break;
				}
				case ERigVMPropertyPathSegmentType::MapValue:
				{
					JsonSegment["Name"] = ToJson(Segment.Name);
					JsonSegment["Type"] = ToJson(FString(TEXT("Map Value")));
					break;
				}
				default:
				{
					checkNoEntry();
					break;
				}
			}
			const FString NativeType = GetCanonicalTypeForProperty(SegmentProperty);

			JsonSegment["NativeType"] = ToJson(SanitizeNativeType(NativeType));
			// Sanitized at emission rather than when chained below: the Resolve_ signatures spell
			// this as a C++ type, but the chain has to carry the canonical name forward.
			JsonSegment["ParentType"] = ToJson(SanitizeNativeType(ParentNativeType));
			JsonSegments.push_back(JsonSegment);
			ParentNativeType = NativeType;
		}
		JsonPropertyPath["Segments"] = JsonSegments;
	}
	return JsonPropertyPath;
}

inja::json FRigVMCodeConverter::ToJson(ERigVMPinDirection InDirection, const FProperty* InProperty, const FString& InDefaultValue, int32 InMemoryType)
{
	check(InProperty);
	
	inja::json JsonDescription = inja::json::object();

	const FString PropertyName = SanitizePropertyName(InProperty->GetName(), InMemoryType);
	JsonDescription["Name"] = ToJson(PropertyName);
	JsonDescription["OriginalName"] = ToJson(InProperty->GetName());

	const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(InProperty);
	const FProperty* InnerProperty = ArrayProperty ? ArrayProperty->Inner : InProperty;
	const FStructProperty* StructProperty = CastField<FStructProperty>(InnerProperty);
	const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(InnerProperty);

	JsonDescription["NativeType"] = ToJson(SanitizeNativeType(GetCanonicalTypeForProperty(InProperty)));
	GetNativePathForProperty(InProperty, JsonDescription);
	JsonDescription["IsArray"] = ArrayProperty != nullptr;
	JsonDescription["IsStruct"] = StructProperty != nullptr;
	JsonDescription["IsObject"] = ObjectProperty != nullptr;

	if (!InDefaultValue.IsEmpty())
	{
		JsonDescription["DefaultValue"] = ToJson(InDefaultValue);
	}

	if (InDirection != ERigVMPinDirection::Invalid)
	{
		JsonDescription["Direction"] = ToJson<ERigVMPinDirection>((int64)InDirection);
	}
	
	return JsonDescription;
}

const FString* FRigVMCodeConverter::FindPromotedVariableArgumentName(const FRigVMOperand& InOperand, int32 InInstructionIndex) const
{
	if (InOperand.GetMemoryType() != ERigVMMemoryType::External)
	{
		return nullptr;
	}

	if (!CallableIndexPerInstruction.IsValidIndex(InInstructionIndex))
	{
		UE_LOGF(LogRigVMDeveloper, Warning,
			"Promoted variable lookup missed: no instruction context (index %d, valid range 0..%d), register %d.",
			InInstructionIndex, CallableIndexPerInstruction.Num() - 1, InOperand.GetRegisterIndex());
		return nullptr;
	}

	const int32 CallableIndex = CallableIndexPerInstruction[InInstructionIndex];
	const int32 VariableIndex = InOperand.GetRegisterIndex();
	if (!PromotedVariablesPerCallable.IsValidIndex(CallableIndex) ||
		!PromotedVariablesPerCallable[CallableIndex].Contains(VariableIndex))
	{
		// Diagnostic. An inline callable promotes nothing and reaches its variables through the
		// context, so a miss there is routine - hence Verbose. So is a miss outside any callable:
		// only SharedFnOperand emits SHARED_FN_EXTERNAL_VAR_NOT_PROMOTED___, and top level code
		// resolves through PropertyMap to the asset's own external variable just below.
		const bool bIsTopLevel = CallableIndex == INDEX_NONE;
		const bool bCallableIsValid = PromotedVariablesPerCallable.IsValidIndex(CallableIndex);
		const int32 NumPromoted = bCallableIsValid ? PromotedVariablesPerCallable[CallableIndex].Num() : 0;

		FString PromotedList;
		if (bCallableIsValid)
		{
			for (const int32 PromotedIndex : PromotedVariablesPerCallable[CallableIndex])
			{
				PromotedList += FString::Printf(TEXT("%d "), PromotedIndex);
			}
		}

		if (!bIsTopLevel && (!bCallableIsValid || NumPromoted > 0))
		{
			UE_LOGF(LogRigVMDeveloper, Warning,
				"Promoted variable lookup missed: instruction %d, callable %d, register %d, promoted set { %ls}.",
				InInstructionIndex, CallableIndex, VariableIndex, *PromotedList);
		}
		else
		{
			UE_LOGF(LogRigVMDeveloper, Verbose,
				"Promoted variable lookup missed: instruction %d, callable %d, register %d, promoted set { %ls}.",
				InInstructionIndex, CallableIndex, VariableIndex, *PromotedList);
		}

		return nullptr;
	}

	return PromotedVariableArgumentNames.IsValidIndex(VariableIndex) ? &PromotedVariableArgumentNames[VariableIndex] : nullptr;
}

inja::json FRigVMCodeConverter::ToJson(const FRigVMOperand& InOperand, const ERigVMPinDirection& InDirection, int32 InInstructionIndex)
{
	inja::json JsonOperand = inja::json::object();
	JsonOperand["Type"] = ToJson<ERigVMMemoryType>((int64)InOperand.GetMemoryType());;
	JsonOperand["NativeType"] = ToJson(SanitizeNativeType(GetNativeTypeForOperand(InOperand, InInstructionIndex)));
	const int32 MemoryTypeIndex = (int32)InOperand.GetMemoryType();
	// Promotion is tested first because an external variable is also in PropertyMap: reaching it
	// through there yields the variable itself, which an extracted callable has no Context to read.
	// Only this branch turns it into the argument the callable is handed.
	if (const FString* PromotedArgumentName = FindPromotedVariableArgumentName(InOperand, InInstructionIndex))
	{
		JsonOperand["CallableArgumentName"] = ToJson(*PromotedArgumentName);
	}
	else if (const int32* RemappedRegisterIndex = PropertyMap.Find({MemoryTypeIndex, InOperand.GetRegisterIndex()}))
	{
		JsonOperand["Property"] = *RemappedRegisterIndex;
	}
	else if (const TTuple<int32,int32,FName>* CallableArgument = CallableArgumentMap.Find({MemoryTypeIndex, InOperand.GetRegisterIndex()}))
	{
		JsonOperand["CallableArgumentName"] = ToJson(SanitizeName(CallableArgument->Get<2>().ToString()));
	}
	else
	{
		// this is likely a forwarded handle in the original description - which means it relates itself to a function argument.
		checkNoEntry();
	}
	if (InOperand.GetRegisterOffset() != INDEX_NONE)
	{
		const FRigVMPropertyPath* PropertyPath = nullptr;
		if (const TArray<FRigVMPropertyPath>* Paths = GetPropertyPathsByType(InOperand.GetMemoryType()))
		{
			PropertyPath = &(*Paths)[InOperand.GetRegisterOffset()];
		}
		else
		{
			// debug properties should not have any property paths
			checkNoEntry();
		}

		check(PropertyPath);
		const uint32 Hash = GetPropertyPathHash(*PropertyPath);
		check(PropertyPathMap.Contains(Hash));
		JsonOperand["PropertyPath"] = PropertyPathMap.FindChecked(Hash);
	}
	JsonOperand["Direction"] = ToJson<ERigVMPinDirection>(static_cast<int64>(InDirection));
	return JsonOperand;
}

inja::json FRigVMCodeConverter::ToJson(const UEnum* InEnum, int64 InEnumValue, bool bTrimWhiteSpace)
{
	check(InEnum);
	const FText TextValue = InEnum->GetDisplayNameTextByValue(InEnumValue);
	check(!TextValue.IsEmpty());
	FString StringValue = TextValue.ToString();
	if (bTrimWhiteSpace)
	{
		StringValue.ReplaceInline(TEXT(" "), TEXT(""));
	}
	return ToJson(TextValue);
}

inja::json FRigVMCodeConverter::ToJson(const FString& InString)
{
	return StringCast<ANSICHAR>(*InString).Get();
}

inja::json FRigVMCodeConverter::ToJson(const FName& InName)
{
	return ToJson(InName.ToString());
}

inja::json FRigVMCodeConverter::ToJson(const FText& InText)
{
	return ToJson(InText.ToString());
}

FString FRigVMCodeConverter::FromJson(const inja::json& InJson)
{
	return FromJson(InJson.get<inja::json::string_t>());
}

FString FRigVMCodeConverter::FromJson(const std::string& InJson)
{
	//return (TCHAR*)StringCast<TCHAR>(InJson.c_str()).Get();
	return StringCast<TCHAR>(InJson.c_str()).Get();
}

inja::json FRigVMCodeConverter::GetLazyBlocks(int32 InFirstInstruction, int32 InLastInstruction, int32 CallableIndex, int32 BlockIndex)
{
	TSharedPtr<FRigVMRegistryReadLock> ReadLock;
	FRigVMRegistryHandle* Registry = nullptr;
	// A function's compilation data carries no registry, so there is no VM here to ask; the
	// global registry already covers that case and is a superset of any localized one.
	if (VM && VM->LocalizedRegistry.IsValid())
	{
		Registry = &VM->LocalizedRegistry->GetHandle_NoLock();
	}
	else
	{
		ReadLock = MakeShared<FRigVMRegistryReadLock>();
		Registry = ReadLock.Get();
	}

	inja::json JsonLazyBlocks = inja::json::array();
	TSet<int32> UniqueBlockIndices;
	for (int32 InstructionIndex = InFirstInstruction; InstructionIndex <= InLastInstruction; InstructionIndex++)
	{
		const FRigVMInstruction& Instruction = Instructions[InstructionIndex];
		if (Instruction.OpCode != ERigVMOpCode::Execute)
		{
			continue;
		}

		if (CallableIndexPerInstruction[InstructionIndex] != CallableIndex)
		{
			continue;
		}
		if (BlockIndexPerInstruction[InstructionIndex] != BlockIndex)
		{
			continue;
		}
		
		const FRigVMExecuteOp& ExecuteOp = ByteCode->GetOpAt<FRigVMExecuteOp>(Instruction);
		const FRigVMOperandArray& Operands = ByteCode->GetOperandsForOp(Instruction);
		const FRigVMFunction* Function = SourceFunctions[ExecuteOp.CallableIndex];
		check(Function->Arguments.Num() <= Operands.Num());

		for (int32 ArgumentIndex = 0; ArgumentIndex < Function->Arguments.Num(); ArgumentIndex++)
		{
			if (LazyFunctionArguments.Contains({Function->Index, ArgumentIndex}))
			{
				for (int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
				{
					if (const FRigVMBranchInfo* LazyBlock = ByteCode->FindBranch(Instruction.Index, OperandIndex))
					{
						if (!UniqueBlockIndices.Contains(LazyBlock->Index))
						{
							FString NativeType = Function->Arguments[ArgumentIndex].Type;
							if (NativeType.RemoveFromStart(TEXT("TRigVMLazyValue<")))
							{
								NativeType.RemoveFromEnd(TEXT(">"));
							}

							const FRigVMOperand& Operand = Operands[OperandIndex];

							FName ArgumentName = NAME_None;
							if (Function->Factory)
							{
								ArgumentName = Function->Factory->GetArgumentNameForOperandIndex(OperandIndex, Operands.Num(), *Registry);
								int32 ArgumentIndexFromOperand = Function->GetArgumentIndex(ArgumentName);
								if (ArgumentIndexFromOperand == INDEX_NONE)
								{
									const FString ArgumentNameString = ArgumentName.ToString();
									FString ArgumentNamePrefix, ArgumentNameSuffix;
									if (ArgumentNameString.Split(TEXT("_"), &ArgumentNamePrefix, &ArgumentNameSuffix, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
									{
										ArgumentName = *ArgumentNamePrefix;
										ArgumentIndexFromOperand = Function->GetArgumentIndex(*ArgumentNamePrefix);
									}
								}

								if (ArgumentIndexFromOperand != ArgumentIndex)
								{
									continue;
								}
							}
							else if (OperandIndex != ArgumentIndex)
							{
								continue;
							}
							else
							{
								ArgumentName = Function->Arguments[ArgumentIndex].Name;
							}
							
							const FString LazyValueName = FString::Printf(TEXT("%s_%d_%d"), *LazyBlock->Label.ToString(), Instruction.Index, OperandIndex);
							FString SanitizedNativeType = SanitizeNativeType(NativeType);
							if (Function->IsFixedSizeArray(ArgumentName))
							{
								SanitizedNativeType = RigVMTypeUtils::BaseTypeFromArrayType(SanitizedNativeType);
							}

							inja::json JsonLazyBlock = inja::json::object();
							JsonLazyBlock["BlockIndex"] = LazyBlock->Index;
							JsonLazyBlock["LazyValueName"] = ToJson(LazyValueName);
							JsonLazyBlock["NativeType"] = ToJson(SanitizedNativeType);
							JsonLazyBlock["Operand"] = ToJson(Operand, ERigVMPinDirection::Input, InstructionIndex);
							JsonLazyBlocks.push_back(JsonLazyBlock);

							LazyProperties.AddUnique({LazyValueName, SanitizedNativeType});
						}
						
						UniqueBlockIndices.Add(LazyBlock->Index);
					}
				}
			}
		}
	}
	return JsonLazyBlocks;
}

bool FRigVMCodeConverter::ProcessDependency(const UObject* InObject)
{
	if (!InObject)
	{
		return true;
	}
	// User defined structs and enums are assets, so they are never native. Each gets a generated
	// nativized type instead, whose header the templates include rather than this dependency scan.
	const bool bIsUserDefinedType = InObject->IsA<UUserDefinedStruct>() || InObject->IsA<UUserDefinedEnum>();
	if (!InObject->IsNative() && !bIsUserDefinedType)
	{
		UE_LOGF(LogRigVMDeveloper, Error, "Unsupported non-native dependency: '%ls'", *InObject->GetPathName());
		bHasError = true;
		return false;
	}
	if (KnownDependencies.Contains(InObject))
	{
		return true;
	}
	KnownDependencies.Add(InObject);

	if (const UStruct* Struct = Cast<UStruct>(InObject))
	{
		if (Struct->IsChildOf(FRigVMStruct::StaticStruct()))
		{
			FString FunctionModuleName = Struct->GetPackage()->GetName();
			if (FunctionModuleName.Contains(TEXT("/")))
			{
				FunctionModuleName.Split(TEXT("/"), nullptr, &FunctionModuleName, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
			}
			Libraries.AddUnique(FunctionModuleName);

			static const FString PrivatePrefix = TEXT("Private/");
			static const FString PublicPrefix = TEXT("Public/");

			FString RelativeHeaderPath;
#if WITH_EDITOR
			Struct->GetStringMetaDataHierarchical(TEXT("ModuleRelativePath"), &RelativeHeaderPath);
#endif
			if(RelativeHeaderPath.StartsWith(PrivatePrefix))
			{
				ProcessInclude(RelativeHeaderPath.Mid(PrivatePrefix.Len()));
			}
			else if(RelativeHeaderPath.StartsWith(PublicPrefix))
			{
				ProcessInclude(RelativeHeaderPath.Mid(PublicPrefix.Len()));
			}
			else
			{
				ProcessInclude(FPaths::Combine(FunctionModuleName, RelativeHeaderPath));
			}
			return true;
		}

		if (Struct == URigVM::StaticClass() ||
			Struct == FRigVMByteCode::StaticStruct() || 
			Struct->IsChildOf(FRigVMExecutePin::StaticStruct()) ||
			Struct->IsChildOf(FRigVMBaseOp::StaticStruct()) ||
			Struct->IsChildOf(URigVMMemoryStorage::StaticClass()))
		{
			Libraries.AddUnique(TEXT("RigVM"));
			Includes.AddUnique(TEXT("RigVMCore/RigVMCore.h"));
			Includes.AddUnique(TEXT("RigVMModule.h"));
			return true;
		}		
	}

	return true;
}

void FRigVMCodeConverter::ProcessInclude(const FString& InInclude)
{
	// todo: clean up paths... make relative to this path
	Includes.AddUnique(InInclude);
}

FString FRigVMCodeConverter::GetCallableIncludePath(const FRigVMCallableInfo* InCallable, const FString& InUniqueShortName) const
{
	const FString BareHeaderName = InUniqueShortName + TEXT("_NativizedFn.h");
	if (!InCallable)
	{
		return BareHeaderName;
	}

	// The callable's name is '<host object path>:<function name>', so the owning package is
	// everything before the object name.
	FString OwningPackagePath = InCallable->Name.ToString();
	OwningPackagePath.Split(TEXT("."), &OwningPackagePath, nullptr);

	const FString AssetPackagePath = (EditorAsset && EditorAsset->GetObject())
		? EditorAsset->GetObject()->GetOutermost()->GetName() : FString();

	// Ours to emit: it lands next to the file that includes it, and it has no registry entry yet
	// anyway - the bare name is both what resolves and what the file will be called.
	if (AssetPackagePath.IsEmpty() || OwningPackagePath.IsEmpty() || OwningPackagePath == AssetPackagePath)
	{
		return BareHeaderName;
	}

	// Owned elsewhere, so it is already compiled into another module. Ask that module where it put
	// the header instead of assuming a folder: the registry reports the path actually used, so any
	// layout the owner chose works and none is baked in here.
	const FRigVMFunction* RegisteredFunction = FRigVMRegistry_RWLock::Get().FindFunctionByCallableHash(
		FRigVMRegistry_NoLock::GetNativizedCallableKey(InCallable->Name.ToString(), InCallable->FunctionHash));
	if (!RegisteredFunction || !RegisteredFunction->Struct)
	{
		return BareHeaderName;
	}

	FString ModuleRelativePath;
#if WITH_EDITOR
	RegisteredFunction->Struct->GetStringMetaDataHierarchical(TEXT("ModuleRelativePath"), &ModuleRelativePath);
#endif
	if (ModuleRelativePath.IsEmpty())
	{
		return BareHeaderName;
	}

	// A dependent module's include path starts inside Public, so that prefix is not part of the
	// include. Private is stripped the same way: it cannot be included across modules at all, and
	// reporting the real relative path says more about why than a bare name would.
	static const FString PublicPrefix = TEXT("Public/");
	static const FString PrivatePrefix = TEXT("Private/");
	if (ModuleRelativePath.StartsWith(PublicPrefix))
	{
		return ModuleRelativePath.Mid(PublicPrefix.Len());
	}
	if (ModuleRelativePath.StartsWith(PrivatePrefix))
	{
		return ModuleRelativePath.Mid(PrivatePrefix.Len());
	}
	return ModuleRelativePath;
}

void FRigVMCodeConverter::AddUserDefinedType(const UObject* InCPPTypeObject)
{
	// TArray<T> and T share a CPPTypeObject, so AddUnique collapses them together.
	if (const UUserDefinedStruct* UserDefinedStruct = Cast<UUserDefinedStruct>(InCPPTypeObject))
	{
		UserDefinedStructs.AddUnique(UserDefinedStruct);
	}
	else if (const UUserDefinedEnum* UserDefinedEnum = Cast<UUserDefinedEnum>(InCPPTypeObject))
	{
		UserDefinedEnums.AddUnique(UserDefinedEnum);
	}
}

bool FRigVMCodeConverter::DiscoverUserDefinedTypes()
{
	UserDefinedStructs.Reset();
	UserDefinedEnums.Reset();

	// The members RunConversion reads allow a source that is not a VM, but every caller today
	// supplies one. Without a VM there is no registry to walk, so there is nothing to discover -
	// a compilation-data source would have to be handed its types rather than find them here.
	if (!VM)
	{
		return true;
	}

	// Forced because the CVar that gates localized registries would otherwise skip creation.
	if (!VM->CreateLocalizedRegistryIfRequired(true))
	{
		UE_LOGF(LogRigVMDeveloper, Error, "Unable to create the localized registry for '%ls'. User defined types cannot be discovered.", *VM->GetPathName());
		bHasError = true;
		return false;
	}

	const FRigVMRegistry_NoLock* LocalizedRegistry = VM->GetLocalizedRegistry();
	if (!ensureMsgf(LocalizedRegistry, TEXT("FRigVMCodeConverter: Localized registry is null for '%s'"), *VM->GetPathName()))
	{
		bHasError = true;
		return false;
	}

	for (int32 TypeIndex = 0; TypeIndex < LocalizedRegistry->NumTypes_NoLock(); TypeIndex++)
	{
		AddUserDefinedType(LocalizedRegistry->GetType_NoLock(TypeIndex).CPPTypeObject);
	}

	// The localized registry does not cover every external variable type: one reached only through
	// property paths is absent from it. The variable descriptions are authoritative, so read those too.
	for (const FRigVMGraphVariableDescription& Variable : SourceVariables)
	{
		AddUserDefinedType(Variable.CPPTypeObject.Get());
	}

	// A type reached only as another struct's field never enters the registry. Index based so
	// that structs appended below are expanded in turn, making the closure transitive.
	for (int32 StructIndex = 0; StructIndex < UserDefinedStructs.Num(); StructIndex++)
	{
		for (TFieldIterator<const FProperty> FieldIt(UserDefinedStructs[StructIndex]); FieldIt; ++FieldIt)
		{
			const FProperty* Field = *FieldIt;
			while (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Field))
			{
				Field = ArrayProperty->Inner;
			}

			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Field))
			{
				AddUserDefinedType(StructProperty->Struct);
			}
			else
			{
				AddUserDefinedType(GetEnumForProperty(Field));
			}
		}
	}

	// Sort by path so generated output is stable across runs - registry order is not.
	const auto ByPathName = [](const UObject* A, const UObject* B) -> bool
	{
		return A->GetPathName().Compare(B->GetPathName()) < 0;
	};
	Algo::Sort(UserDefinedStructs, ByPathName);
	Algo::Sort(UserDefinedEnums, ByPathName);

	// Registered here, before any producer runs, so every emitted C++ type picks up the
	// nativized name while the canonical name stays free to resolve to the asset.
	for (const UUserDefinedStruct* UserDefinedStruct : UserDefinedStructs)
	{
		NativeTypeMap.Add(RigVMTypeUtils::GetUniqueStructTypeName(UserDefinedStruct), GetNativizedTypeName(UserDefinedStruct));
	}
	for (const UUserDefinedEnum* UserDefinedEnum : UserDefinedEnums)
	{
		NativeTypeMap.Add(RigVMTypeUtils::CPPTypeFromEnum(UserDefinedEnum), GetNativizedTypeName(UserDefinedEnum));
	}

	for (const UUserDefinedStruct* UserDefinedStruct : UserDefinedStructs)
	{
		UE_LOGF(LogRigVMDeveloper, Display, "Discovered user defined struct '%ls' (%ls).",
			*UserDefinedStruct->GetPathName(), *RigVMTypeUtils::GetUniqueStructTypeName(UserDefinedStruct));
	}
	for (const UUserDefinedEnum* UserDefinedEnum : UserDefinedEnums)
	{
		UE_LOGF(LogRigVMDeveloper, Display, "Discovered user defined enum '%ls' (%ls).",
			*UserDefinedEnum->GetPathName(), *RigVMTypeUtils::CPPTypeFromEnum(UserDefinedEnum));
	}

	return true;
}

FString FRigVMCodeConverter::SanitizeName(const FString& InString)
{
	FString Result = InString;

	for (int32 i = 0; i < Result.Len(); ++i)
	{
		TCHAR& C = Result[i];

		const bool bGoodChar = FChar::IsAlpha(C) ||					 // Any letter
			(C == '_') ||											 // _ anytime
			(FChar::IsDigit(C) && i > 0);							 // 0-9 anytime after the first char
		if (!bGoodChar)
		{
			C = '_';
		}
	}

	Result.ReplaceInline(TEXT(" "), TEXT("_"));
	while (Result.StartsWith(TEXT("_")))
	{
		Result.RightChopInline(1);
	}
	while (Result.EndsWith(TEXT("_")))
	{
		Result.LeftChopInline(1);
	}
	return Result;
}

FString FRigVMCodeConverter::GetPromotedVariableArgumentName(const FName& InVariableName)
{
	// Prefixed so a promoted variable can never collide with one of the callable's own arguments.
	return TEXT("Nativized_Variable_") + SanitizeName(InVariableName.ToString());
}

FString FRigVMCodeConverter::SanitizeNativeType(const FString& InString) const
{
	FString Result = InString.Replace(TEXT(" "), TEXT(""));
	if (const FString* RemappedNativeType = NativeTypeMap.Find(Result))
	{
		return *RemappedNativeType;
	}

	// A remapped element type has to survive being wrapped in an array. The whole string lookup
	// above still wins, so the 2D array wrappers keep their own remap.
	if (RigVMTypeUtils::IsArrayType(Result))
	{
		return RigVMTypeUtils::ArrayTypeFromBaseType(SanitizeNativeType(RigVMTypeUtils::BaseTypeFromArrayType(Result)));
	}
	return Result;
}

FString FRigVMCodeConverter::SanitizePropertyName(const FString& InString, int32 InMemoryType)
{
	FString Result = InString;
	Result.RemoveFromEnd(TEXT("__Const"));
	Result.RemoveFromStart(TEXT("RigVMModel___"));
	if (Result.StartsWith(TEXT("Hash")))
	{
		// for ex: Hash2058268237____AddVectorTwice_Entry_B
		int32 SeparatorIndex = INDEX_NONE;
		if (Result.FindChar(TEXT('_'), SeparatorIndex))
		{
			if (Result.Mid(4, SeparatorIndex - 4).IsNumeric())
			{
				Result.RightChopInline(SeparatorIndex+1);
			}
		}
	}

	const FString SanitizedResult = SanitizeName(Result);
	Result = SanitizedResult;

	int32 SuffixIndex = 0;
	while (UniquePropertyNames.Contains({InMemoryType, Result}))
	{
		Result = SanitizedResult + TEXT("_") + FString::FromInt(++SuffixIndex);
	}
	UniquePropertyNames.Add({InMemoryType, Result});

	return Result; 
}

uint32 FRigVMCodeConverter::GetPropertyPathHash(const FRigVMPropertyPath& InPropertyPath)
{
	// Identifies the resolver the path emits, not the path itself. GetName is what the resolver
	// is named from, so hashing it keeps the two in step: an array element is identified by its
	// index alone, because the array it came from is not part of the resolver's signature.
	return GetTypeHash(InPropertyPath.GetName());
}

void FRigVMCodeConverter::GetNativePathForProperty(const FProperty* InProperty, inja::json& OutJsonObject)
{
	check(InProperty);
	const FProperty* Property = InProperty;
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
	{
		Property = ArrayProperty->Inner;
	}
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
	{
		if (EnumProperty->GetEnum())
		{
			OutJsonObject["NativePath"] = GetNativePath(EnumProperty->GetEnum());
		}
	}
	else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
	{
		if (ByteProperty->Enum)
		{
			OutJsonObject["NativePath"] = GetNativePath(ByteProperty->Enum);
		}
	}
	else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		if (StructProperty->Struct)
		{
			OutJsonObject["NativePath"] = GetNativePath(StructProperty->Struct);
		}
	}
	else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
	{
		if (ObjectProperty->PropertyClass)
		{
			OutJsonObject["NativePath"] = GetNativePath(ObjectProperty->PropertyClass);
		}
	}
}

inja::json FRigVMCodeConverter::GetNativePath(const UObject* InObject)
{
	check(InObject);
	const FString PathName = InObject->GetPathName();
	if (!NativePathMap.Contains(PathName))
	{
		NativePathMap.Add(PathName, InObject);
	}
	return ToJson(PathName);
}

const UEnum* FRigVMCodeConverter::GetEnumForProperty(const FProperty* InProperty)
{
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InProperty))
	{
		return EnumProperty->GetEnum();
	}
	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(InProperty))
	{
		return ByteProperty->Enum;
	}
	return nullptr;
}

FString FRigVMCodeConverter::GetCanonicalTypeForProperty(const FProperty* InProperty)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
	{
		return RigVMTypeUtils::GetUniqueStructTypeName(StructProperty->Struct);
	}
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(InProperty))
	{
		return RigVMTypeUtils::ArrayTypeFromBaseType(GetCanonicalTypeForProperty(ArrayProperty->Inner));
	}
	// GetCPPType reports a user defined enum as its bare asset name, which names no C++ type and
	// matches no registry entry. Native enums are left alone deliberately: a byte enum reports
	// TEnumAsByte<E>, and substituting the bare name there would change the property's size.
	if (const UUserDefinedEnum* UserDefinedEnum = Cast<UUserDefinedEnum>(GetEnumForProperty(InProperty)))
	{
		return RigVMTypeUtils::CPPTypeFromEnum(UserDefinedEnum);
	}

	FString ExtendedType;
	const FString BaseType = InProperty->GetCPPType(&ExtendedType);
	return BaseType + ExtendedType;
}

const FRigVMMemoryStorageStruct* FRigVMCodeConverter::GetMemoryByType(ERigVMMemoryType InMemoryType) const
{
	switch (InMemoryType)
	{
		case ERigVMMemoryType::Literal:
		{
			return LiteralMemory;
		}
		case ERigVMMemoryType::Work:
		{
			return WorkMemory;
		}
		default:
		{
			// External has no storage struct and Debug memory cannot be nativized.
			return nullptr;
		}
	}
}

const TArray<FRigVMPropertyPath>* FRigVMCodeConverter::GetPropertyPathsByType(ERigVMMemoryType InMemoryType) const
{
	if (InMemoryType == ERigVMMemoryType::External)
	{
		return ExternalPropertyPaths;
	}
	if (const FRigVMMemoryStorageStruct* Memory = GetMemoryByType(InMemoryType))
	{
		return &Memory->GetPropertyPaths();
	}
	return nullptr;
}

FString FRigVMCodeConverter::GetNativeTypeForOperand(const FRigVMOperand& InOperand, int32 InInstructionIndex) const
{
	FString CPPTypeString;
	if (InOperand.GetMemoryType() == ERigVMMemoryType::External)
	{
		if (InOperand.GetRegisterOffset() != INDEX_NONE)
		{
			const FRigVMPropertyPath& PropertyPath = (*ExternalPropertyPaths)[InOperand.GetRegisterOffset()];
			CPPTypeString = GetCanonicalTypeForProperty(PropertyPath.GetTailProperty());
		}
		else
		{
			CPPTypeString = SourceVariables[InOperand.GetRegisterIndex()].CPPType;
		}
	}
	else
	{
		const FProperty* Property;
		if (InOperand.GetRegisterOffset() != INDEX_NONE)
		{
			const FRigVMPropertyPath& PropertyPath = (*GetPropertyPathsByType(InOperand.GetMemoryType()))[InOperand.GetRegisterOffset()];
			Property = PropertyPath.GetTailProperty();
		}
		else
		{
			Property = GetMemoryByType(InOperand.GetMemoryType())->GetProperty(InOperand.GetRegisterIndex());

			// we are within a callable - look up the callable for this instruction
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				if (StructProperty->Struct == FRigVMForwardedMemoryHandle::StaticStruct())
				{
					if (InInstructionIndex != INDEX_NONE)
					{
						const FRigVMCallableInfo* CallableForInstruction = ByteCode->FindCallableForInstruction(InInstructionIndex);
						check(CallableForInstruction);

						for (int32 CallableArgumentIndex = 0; CallableArgumentIndex < CallableForInstruction->Arguments.Num(); CallableArgumentIndex++)
						{
							const FRigVMCallableArgument& CallableArgument = CallableForInstruction->Arguments[CallableArgumentIndex];
							if (CallableArgument.ForwardedOperand.GetMemoryType() == InOperand.GetMemoryType() &&
								CallableArgument.ForwardedOperand.GetRegisterIndex() == InOperand.GetRegisterIndex())
							{
								const FRigVMOperand& InterfaceOperand = CallableArgument.InterfaceOperand;
								Property = GetMemoryByType(InterfaceOperand.GetMemoryType())->GetProperty(InterfaceOperand.GetRegisterIndex());
								break;
							}
						}
					}
				}
			}
		}

		CPPTypeString = GetCanonicalTypeForProperty(Property);
	}
	return CPPTypeString;
}

const UObject* FRigVMCodeConverter::FindObjectFromNativePath(const FString& InNativePath) const
{
	if(const UObject** ObjectPtr = NativePathMap.Find(InNativePath))
	{
		return *ObjectPtr;
	}
	
	const UObject* Object = RigVMTypeUtils::FindObjectFromCPPTypeObjectPath(InNativePath);
	NativePathMap.Add(InNativePath, Object);
	return Object;
}

TSharedPtr<FRigVMCodeOutput> FRigVMCodeConverter::Render(const TSharedPtr<FRigVMCodeTemplate>& InTemplate)
{
	if(HasError())
	{
		return nullptr;
	}
	
	TSharedPtr<FRigVMCodeOutput> Output = MakeShared<FRigVMCodeOutput>();
	Output->Name = InTemplate->Name;
	Output->OutputFolder = Settings.OutputFolder;
	Output->FilePath = FPaths::Combine(Settings.OutputFolder, InTemplate->Name.Replace(TEXT("AssetName"), *GetAssetName()));
	InTemplate->LoadIfRequired();

	const FString TemplateFolder = FPaths::GetPath(InTemplate->FilePath);

	const std::string Content = StringCast<ANSICHAR>(*InTemplate->GetContent()).Get();
	const std::string_view ContentView(Content.c_str(), Content.length());

	FRigVMCodeEnvironment Environment(TemplateFolder, this);

#if PLATFORM_EXCEPTIONS_DISABLED
	Output->Content = FromJson(Environment.render(ContentView, Json));
#else
	try
	{
		Output->Content = FromJson(Environment.render(ContentView, Json));
	}
	catch (inja::RenderError& e)
	{
		Output->ErrorMessage = FString(FromJson(e.message));
		Output->Content.Reset();
		UE_LOGF(LogRigVMDeveloper, Error, "Unexpected render error: '%ls', line %d, column %d\n\n%ls", *Output->ErrorMessage, (int32)e.location.line, (int32)e.location.column, *FString(FromJson(e.templatecontent)));
	}
	catch (inja::InjaError& e)
	{
		Output->ErrorMessage = FString(FromJson(e.message));
		Output->Content.Reset();
		UE_LOGF(LogRigVMDeveloper, Error, "Unexpected template error: '%ls'", *Output->ErrorMessage);
	}
#endif

	// Rendering never touches disk. FRigVMCodeGenerator::GenerateAll writes the whole set at the
	// end, once it knows every template rendered and every function the asset calls resolved.
	return Output;
}
