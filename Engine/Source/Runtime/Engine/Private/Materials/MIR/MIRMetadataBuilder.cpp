// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MIR/MIRMetadataBuilder.h"

#if WITH_EDITOR

#include "Materials/MIR/MIRInternal.h"
#include "Materials/MIR/MIRTypes.h"
#include "Materials/MIR/MIRUtils.h"
#include "Materials/MIR/MIRValues.h"
#include "Materials/MaterialExpression.h"

namespace MIR
{

using FValueContextInsight = FMaterialInsights::FValueContextInsight;
using FValueOriginInsight = FMaterialInsights::FValueOriginInsight;
using FConnectionInsight = FMaterialInsights::FConnectionInsight;

static const FValueContextInsight* InternContext(FMetadataBuilder& Builder, const FValueContextInsight* Parent, const UMaterialExpression* SubgraphExpression)
{
	FValueContextInsight Prototype;
	Prototype.Parent = Parent;
	Prototype.SubgraphExpression = SubgraphExpression;

	if (const FValueContextInsight* const* Existing = Builder.ValueContextInsightSet.Find(&Prototype))
	{
		return *Existing;
	}

	auto Node = MIR::MemStackAlloc<FValueContextInsight>(Builder.Insights->Allocator);
	Node->Parent = Parent;
	Node->SubgraphExpression = SubgraphExpression;
	Builder.ValueContextInsightSet.Add(Node);

	return Node;
}

static const FValueOriginInsight* InternOrigin(FMetadataBuilder& Builder, UMaterialExpression* OriginExpression, const FValueContextInsight* Context)
{
	FValueOriginInsight Prototype;
	Prototype.OriginExpression = OriginExpression;
	Prototype.Context = Context;

	if (const FValueOriginInsight* const* Existing = Builder.ValueOriginInsightSet.Find(&Prototype))
	{
		return *Existing;
	}

	auto Node = MIR::MemStackAlloc<FValueOriginInsight>(Builder.Insights->Allocator);
	Node->OriginExpression = OriginExpression;
	Node->Context = Context;
	Builder.ValueOriginInsightSet.Add(Node);

	return Node;
}

void FMetadataBuilder::Setup(FMaterialInsights* InInsights)
{
	Insights = InInsights;
	ContextKeyToInsight.Empty();
	ValueOriginInsightSet.Empty();
	ValueContextInsightSet.Empty();
	ValueToSource.Empty();
	ConnectionInsightOutputValues.Empty();
	CurrentOrigin = nullptr;
	CurrentSubgraph = nullptr;
}

void FMetadataBuilder::OnSubgraphContextCreated(const FSubgraphContext* Context, const FSubgraphContext* ParentContext, const UMaterialExpression* SubgraphExpression)
{
	if (!Insights)
	{
		return;
	}

	const FValueContextInsight* ParentInsight = ContextKeyToInsight.FindRef(ParentContext);

	// A null SubgraphExpression means "not a real scope", so we skip creating a node and just reuse the parent's.
	// That way chains stay clean and equivalent origins dedupe to the same entry.
	const FValueContextInsight* ContextInsight = SubgraphExpression ? InternContext(*this, ParentInsight, SubgraphExpression) : ParentInsight;

	ContextKeyToInsight.Add(Context, ContextInsight);
}

void FMetadataBuilder::OnEnteredExpression(UMaterialExpression* OriginExpression, const FSubgraphContext* Context)
{
	// Track the subgraph regardless of whether insights are enabled. Error reporting relies on it.
	CurrentSubgraph = Context;

	if (!Insights)
	{
		return;
	}

	const FValueContextInsight* ContextInsight = ContextKeyToInsight.FindRef(Context);
	CurrentOrigin = InternOrigin(*this, OriginExpression, ContextInsight);
}

void FMetadataBuilder::OnValueEmitted(const MIR::FValue* NewValue, UMaterialExpression* SourceExpression)
{
	// FindOrAdd preserves the first recorded source: deduped re-emissions don't overwrite the original.
	if (NewValue && SourceExpression)
	{
		ValueToSource.FindOrAdd(NewValue, FValueSource{ SourceExpression, CurrentSubgraph });
	}

	if (!Insights || !CurrentOrigin)
	{
		return;
	}
	Insights->ValueOriginInsights.AddUnique(NewValue, CurrentOrigin);
}

FMetadataBuilder::FValueSource FMetadataBuilder::FindValueSource(const MIR::FValue* Value) const
{
	if (!Value)
	{
		return {};
	}

	const FValueSource* Found = ValueToSource.Find(Value);
	return Found ? *Found : FValueSource{};
}

void FMetadataBuilder::OnConnection(const UObject* InputObject, int32 InputIndex, const UMaterialExpression* OutputExpression, int32 OutputIndex, const MIR::FValue* OutputValue)
{
	if (!Insights || !OutputValue || OutputValue->Type.IsPoison() || !OutputExpression)
	{
		return;
	}

	FConnectionInsight Insight {
		.InputObject = InputObject,
		.OutputExpression = OutputExpression,
		.InputIndex = InputIndex,
		.OutputIndex = OutputIndex,
		.ValueType = OutputValue->Type.ToValueType(),
		.bIsHalf = false,		// Resolved by FinalizeConnectionInsightPrecision after the analyzer's precision passes.
	};

	Insights->ConnectionInsights.Push(Insight);
	ConnectionInsightOutputValues.Push(OutputValue);
}

void FMetadataBuilder::FinalizeConnectionInsightPrecision()
{
	if (!Insights)
	{
		return;
	}

	TArray<FConnectionInsight>& ConnectionInsights = Insights->ConnectionInsights;
	const int32 Count = ConnectionInsights.Num();
	checkSlow(Count == ConnectionInsightOutputValues.Num());

	for (int32 Index = 0; Index < Count; ++Index)
	{
		const MIR::FValue* Value = ConnectionInsightOutputValues[Index];
		if (Value && Value->HasFlags(MIR::EValueFlags::Analysis_Half))
		{
			ConnectionInsights[Index].bIsHalf = true;
		}
	}

	// Side-table has served its purpose; release it so the builder can be reused.
	ConnectionInsightOutputValues.Empty();
}

bool FMetadataBuilder::FValueOriginInsightKeyFuncs::Matches(KeyInitType A, KeyInitType B)
{
	return A->OriginExpression == B->OriginExpression && A->Context == B->Context;
}

uint32 FMetadataBuilder::FValueOriginInsightKeyFuncs::GetKeyHash(KeyInitType Key)
{
	return HashCombineFast(GetTypeHash(Key->OriginExpression), GetTypeHash(Key->Context));
}

bool FMetadataBuilder::FValueContextInsightKeyFuncs::Matches(KeyInitType A, KeyInitType B)
{
	return A->Parent == B->Parent && A->SubgraphExpression == B->SubgraphExpression;
}

uint32 FMetadataBuilder::FValueContextInsightKeyFuncs::GetKeyHash(KeyInitType Key)
{
	return HashCombineFast(GetTypeHash(Key->Parent), GetTypeHash(Key->SubgraphExpression));
}

} // namespace MIR

#endif // WITH_EDITOR
