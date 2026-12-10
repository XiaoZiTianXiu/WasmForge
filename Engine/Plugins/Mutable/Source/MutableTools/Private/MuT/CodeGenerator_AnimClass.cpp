// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodeGenerator.h"

#include "MuT/ASTOpParameter.h"
#include "MuT/ASTOpAnimClassToMutable.h"
#include "MuT/ASTOpAnimClassLink.h"
#include "MuT/ASTOpAnimClassSkeletalMeshBreak.h"
#include "MuT/ASTOpAnimClassSkeletalMeshObjectBreak.h"
#include "MuT/ASTOpConstantAnimClass.h"
#include "MuT/ASTOpObjectLoad.h"
#include "MuT/ASTOpSwitch.h"
#include "MuT/ASTOpConditional.h"
#include "MuT/NodeAnimClass.h"
#include "MuT/NodeAnimClassConstant.h"
#include "MuT/NodeAnimClassParameter.h"
#include "MuT/NodeAnimClassLink.h"
#include "MuT/NodeAnimClassSwitch.h"
#include "MuT/NodeAnimClassConditional.h"
#include "MuT/NodeAnimClassVariation.h"
#include "MuT/NodeAnimClassSkeletalMeshBreak.h"
#include "MuT/NodeAnimClassSkeletalMeshObjectBreak.h"


namespace UE::Mutable::Private
{
	void CodeGenerator::GenerateAnimClass(FAnimClassGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodeAnimClass>& Node)
	{
		if (!Node)
		{
			Result = FAnimClassGenerationResult();
			return;
		}

		// See if it was already generated
		FGeneratedCacheKey Key;
		Key.Node = Node;
		Key.Options = Options;
		if (TOptional<FAnimClassGenerationResult> Found = GeneratedAnimClasses.Find(Key))
		{
			Result = *Found;
			return;
		}

		// Generate for each different type of node
		switch (Node->GetType()->Type)
		{
		case Node::EType::AnimClassConstant:
			GenerateAnimClass_Constant(Result, Options, static_cast<const NodeAnimClassConstant*>(Node.get()));
			break;

		case Node::EType::AnimClassParameter:
			GenerateAnimClass_Parameter(Result, Options, static_cast<const NodeAnimClassParameter*>(Node.get()));
			break;

		case Node::EType::AnimClassLink:
			GenerateAnimClass_Link(Result, Options, static_cast<const NodeAnimClassLink*>(Node.get()));
			break;

		case Node::EType::AnimClassSwitch:
			GenerateAnimClass_Switch(Result, Options, static_cast<const NodeAnimClassSwitch*>(Node.get()));
			break;

		case Node::EType::AnimClassConditional:
			GenerateAnimClass_Conditional(Result, Options, static_cast<const NodeAnimClassConditional*>(Node.get()));
			break;

		case Node::EType::AnimClassVariation:
			GenerateAnimClass_Variation(Result, Options, static_cast<const NodeAnimClassVariation*>(Node.get()));
			break;

		case Node::EType::AnimClassSkeletalMeshBreak:
			GenerateAnimClass_SkeletalMeshBreak(Result, Options, static_cast<const NodeAnimClassSkeletalMeshBreak*>(Node.get()));
			break;

		case Node::EType::AnimClassSkeletalMeshObjectBreak:
			GenerateAnimClass_SkeletalMeshObjectBreak(Result, Options, static_cast<const NodeAnimClassSkeletalMeshObjectBreak*>(Node.get()));
			break;

		default:
			unimplemented();
		}

		// Cache the result
		Result = GeneratedAnimClasses.FindOrAdd(Key, Result);
	}


	void CodeGenerator::GenerateAnimClass_Constant(FAnimClassGenerationResult& Result, const FGenericGenerationOptions& Options, const NodeAnimClassConstant* Node)
	{
		Ptr<ASTOpConstantAnimClass> Op = new ASTOpConstantAnimClass();
		Op->AnimClassId = Node->AnimClassId;

		Result.AnimClassOp = Op;
	}


	void CodeGenerator::GenerateAnimClass_Parameter(FAnimClassGenerationResult& Result, const FGenericGenerationOptions& Options, const NodeAnimClassParameter* Node)
	{
		Ptr<ASTOpParameter> Op;

		Ptr<ASTOpParameter>* Found = nullptr;
		{
			UE::TUniqueLock Lock(FirstPass.ParameterNodes.Mutex);
			Found = FirstPass.ParameterNodes.GenericParametersCache.Find(Node);
			if (!Found)
			{
				Op = new ASTOpParameter();
				Op->Type = EOpType::SO_PARAMETER;

				Op->Parameter.Name = Node->Name;
				bool bParseOk = FGuid::Parse(Node->UID, Op->Parameter.UID);
				check(bParseOk);
				Op->Parameter.Type = EParameterType::AnimClass;
				Op->Parameter.DefaultValue.Set<FParamSoftObjectType>(FParamSoftObjectType());

				FirstPass.ParameterNodes.GenericParametersCache.Add(Node, Op);
			}
			else
			{
				Op = *Found;
			}
		}

		// The parameter yields a soft object, so it has to be loaded and then wrapped as an Anim Class.
		Ptr<ASTOpObjectLoad> LoadOp = new ASTOpObjectLoad();
		LoadOp->SoftObject = Op;

		Ptr<ASTOpAnimClassToMutable> ToMutableOp = new ASTOpAnimClassToMutable();
		ToMutableOp->Object = LoadOp;

		Result.AnimClassOp = ToMutableOp;
	}


	void CodeGenerator::GenerateAnimClass_Link(FAnimClassGenerationResult& Result, const FGenericGenerationOptions& Options, const NodeAnimClassLink* Node)
	{
		// Start from the base Anim Class.
		GenerateAnimClass(Result, Options, Node->Base);

		// Expand the (tag -> added) map into a chain of AC_LINK ops, each linking one more entry onto
		// the running result.
		for (const TPair<FName, Ptr<NodeAnimClass>>& Link : Node->LinkedAnimClasses)
		{
			Ptr<ASTOpAnimClassLink> Op = new ASTOpAnimClassLink();
			Op->Tag = Link.Key;
			Op->BaseAnimClass = Result.AnimClassOp;

			FAnimClassGenerationResult AddedResult;
			GenerateAnimClass(AddedResult, Options, Link.Value);
			Op->AddedAnimClass = AddedResult.AnimClassOp;

			Result.AnimClassOp = Op;
		}
	}


	void CodeGenerator::GenerateAnimClass_Switch(FAnimClassGenerationResult& OutResult, const FGenericGenerationOptions& Options, const NodeAnimClassSwitch* Node)
	{
		if (Node->Options.Num() == 0)
		{
			OutResult.AnimClassOp = nullptr;
			return;
		}

		Ptr<ASTOpSwitch> SwitchOp = new ASTOpSwitch();
		SwitchOp->Type = EOpType::AC_SWITCH;

		// Variable value
		if (Node->Parameter)
		{
			FScalarGenerationResult ParamResult;
			GenerateScalar(ParamResult, Options, Node->Parameter.get());
			SwitchOp->Variable = ParamResult.op;
		}
		else
		{
			// This argument is required
			SwitchOp->Variable = GenerateMissingScalarCode(TEXT("Switch variable"), 0.0f, Node->GetMessageContext());
		}

		// Options
		for (int32 OptionIndex = 0; OptionIndex < Node->Options.Num(); ++OptionIndex)
		{
			Ptr<ASTOp> Branch = nullptr;

			if (Node->Options[OptionIndex])
			{
				FAnimClassGenerationResult BaseResult;
				GenerateAnimClass(BaseResult, Options, Node->Options[OptionIndex]);
				Branch = BaseResult.AnimClassOp;
			}

			SwitchOp->Cases.Emplace(OptionIndex, SwitchOp, Branch);
		}

		OutResult.AnimClassOp = SwitchOp;
	}


	void CodeGenerator::GenerateAnimClass_Conditional(FAnimClassGenerationResult& OutResult, const FGenericGenerationOptions& Options, const NodeAnimClassConditional* Node)
	{
		Ptr<ASTOpConditional> ConditionalOp = new ASTOpConditional();
		ConditionalOp->type = EOpType::AC_CONDITIONAL;

		// Condition
		if (Node->Condition)
		{
			FBoolGenerationResult ConditionResult;
			GenerateBool(ConditionResult, Options, Node->Condition);
			ConditionalOp->condition = ConditionResult.op;
		}
		else
		{
			// This argument is required
			ConditionalOp->condition = GenerateMissingBoolCode(TEXT("Conditional Condition"), true, Node->GetMessageContext());
		}

		check(ConditionalOp->condition);

		// Options. Neither of them is required: a missing branch means no Anim Class.
		if (Node->True)
		{
			FAnimClassGenerationResult TrueResult;
			GenerateAnimClass(TrueResult, Options, Node->True);
			ConditionalOp->yes = TrueResult.AnimClassOp;
		}

		if (Node->False)
		{
			FAnimClassGenerationResult FalseResult;
			GenerateAnimClass(FalseResult, Options, Node->False);
			ConditionalOp->no = FalseResult.AnimClassOp;
		}

		OutResult.AnimClassOp = ConditionalOp;
	}


	void CodeGenerator::GenerateAnimClass_Variation(FAnimClassGenerationResult& OutResult, const FGenericGenerationOptions& Options, const NodeAnimClassVariation* Node)
	{
		// Default case
		FAnimClassGenerationResult DefaultResult;
		if (Node->DefaultAnimClass)
		{
			GenerateAnimClass(DefaultResult, Options, Node->DefaultAnimClass);
		}

		// Process variations in reverse order, since conditionals are built bottom-up.
		TArray<FAnimClassGenerationResult> ReverseVariations;
		TArray<int32> ReverseVariationsIndices;
		ReverseVariations.Reserve(Node->Variations.Num());
		ReverseVariationsIndices.Reserve(Node->Variations.Num());

		for (int32 VariationIndex = Node->Variations.Num() - 1; VariationIndex >= 0; --VariationIndex)
		{
			int32 TagIndex = -1;
			const FString& Tag = Node->Variations[VariationIndex].Tag;
			for (int32 i = 0; i < FirstPass.Tags.Num(); ++i)
			{
				if (FirstPass.Tags[i].Tag == Tag)
				{
					TagIndex = i;
				}
			}

			if (TagIndex < 0)
			{
				ErrorLog->Add(
					FString::Printf(TEXT("Unknown tag found in anim class variation [%s]."), *Tag),
					ELMT_WARNING,
					Node->GetMessageContext(),
					ELMSB_UNKNOWN_TAG
				);
				continue;
			}

			FAnimClassGenerationResult VariationResult;
			if (const Ptr<NodeAnimClass> VariationAnimClass = Node->Variations[VariationIndex].AnimClass)
			{
				GenerateAnimClass(VariationResult, Options, VariationAnimClass);
			}

			ReverseVariations.Add(VariationResult);
			ReverseVariationsIndices.Add(TagIndex);
		}

		Ptr<ASTOp> CurrentOp;

		// Default case
		if (Node->DefaultAnimClass)
		{
			CurrentOp = DefaultResult.AnimClassOp;
		}

		// Variations
		for (int32 ReverseVariationIndex = 0; ReverseVariationIndex < ReverseVariations.Num(); ++ReverseVariationIndex)
		{
			const int32 TagIndex = ReverseVariationsIndices[ReverseVariationIndex];
			const FAnimClassGenerationResult& VariationResult = ReverseVariations[ReverseVariationIndex];

			Ptr<ASTOpConditional> Conditional = new ASTOpConditional;
			Conditional->type = EOpType::AC_CONDITIONAL;
			Conditional->no = CurrentOp;
			Conditional->yes = VariationResult.AnimClassOp;
			Conditional->condition = FirstPass.Tags[TagIndex].GenericCondition;

			CurrentOp = Conditional;
		}

		OutResult.AnimClassOp = CurrentOp;
	}


	void CodeGenerator::GenerateAnimClass_SkeletalMeshBreak(FAnimClassGenerationResult& OutResult, const FGenericGenerationOptions& Options, const NodeAnimClassSkeletalMeshBreak* Node)
	{
		Ptr<ASTOpAnimClassSkeletalMeshBreak> BreakOp = new ASTOpAnimClassSkeletalMeshBreak();

		// The Post Process Anim Blueprint is mesh-level data, no LODs are required.
		FSkeletalMeshGenerationOptions SkeletalMeshOptions{ Options, nullptr };
		SkeletalMeshOptions.NumLODs = 0;

		FSkeletalMeshGenerationResult SkeletalMeshGenerationResult;
		GenerateSkeletalMesh(SkeletalMeshGenerationResult, SkeletalMeshOptions, Node->SkeletalMesh);
		BreakOp->SkeletalMesh = SkeletalMeshGenerationResult.SkeletalMeshOp;

		OutResult.AnimClassOp = BreakOp;
	}


	void CodeGenerator::GenerateAnimClass_SkeletalMeshObjectBreak(FAnimClassGenerationResult& OutResult, const FGenericGenerationOptions& Options, const NodeAnimClassSkeletalMeshObjectBreak* Node)
	{
		Ptr<ASTOpAnimClassSkeletalMeshObjectBreak> BreakOp = new ASTOpAnimClassSkeletalMeshObjectBreak();

		// The Post Process Anim Blueprint is mesh-level data, no LODs are required.
		FSkeletalMeshGenerationOptions SkeletalMeshOptions{ Options, nullptr };
		SkeletalMeshOptions.NumLODs = 0;

		FSkeletalMeshObjectGenerationResult SkeletalMeshObjectGenerationResult;
		GenerateSkeletalMeshObject(SkeletalMeshObjectGenerationResult, SkeletalMeshOptions, Node->SkeletalMeshObject);
		BreakOp->SkeletalMeshObject = SkeletalMeshObjectGenerationResult.SkeletalMeshOp;

		OutResult.AnimClassOp = BreakOp;
	}
}
