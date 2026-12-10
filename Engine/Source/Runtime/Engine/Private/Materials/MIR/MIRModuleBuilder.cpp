// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MIR/MIRModuleBuilder.h"

#if WITH_EDITOR

#include "Materials/MIR/MIRValueAnalyzer.h"
#include "Materials/MIR/MIRMetadataBuilder.h"
#include "Materials/MIR/MIRModule.h"
#include "Materials/MIR/MIRDebug.h"
#include "Materials/MIR/MIRValues.h"
#include "Materials/MIR/MIRTypes.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MIR/MIRInternal.h"
#include "Materials/MaterialAggregate.h"
#include "Materials/MaterialAttributeDefinitionMap.h"
#include "Materials/MaterialExpressionAbsorptionMediumMaterialOutput.h"
#include "Materials/MaterialExpressionMaterialAttributeLayers.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionSingleLayerWaterMaterialOutput.h"
#include "Materials/MaterialExpressionThinTranslucentMaterialOutput.h"
#include "Materials/MaterialExpressionCustomOutput.h"
#include "Materials/MaterialExpressionVertexInterpolator.h"
#include "Materials/MaterialExpressionSubstrate.h"
#include "Materials/MaterialSharedPrivate.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialDomain.h"
#include "MaterialExpressionIO.h"
#include "MaterialShared.h"
#include "ShaderCompiler.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialInsights.h"
#include "Math/Color.h"
#include "Engine/Texture.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderUtils.h"
#include "Materials/SubstrateTranslatorCommon.h"
#include "Engine/SubsurfaceProfile.h"

namespace MIR {

static TAutoConsoleVariable<int32> CVarMaterialIRDebugDumpLevel(
	TEXT("r.Material.Translator.DebugDump"),
	0,
	TEXT("Whether the material translator should dump debug information about the translated module IR.\n")
	TEXT("0 (Default): No debug dump generated.\n")
	TEXT("1: Dump the material IR instructions to a human-readable textual representation (to '{SavedDir}/Materials/IRDump.txt').\n"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<bool> CVarMaterialIREnableDumpIRGraph(
	TEXT("r.Material.Translator.EnableDumpIRGraph"),
	false,
	TEXT("If true, the material IR translator emits a self-contained interactive HTML use-graph ")
	TEXT("visualization to '{SavedDir}/Materials/IRDumpUseGraph.html' every time a material is built."),
	ECVF_RenderThreadSafe);

// Returns whether given property is a customized UV.
static inline bool IsMaterialPropertyCustomizedUV(EMaterialProperty Property)
{
	return Property >= MP_CustomizedUVs0 && Property <= MP_LastCustomizedUVs;
}

// Declare some property names referenced in multiple places below.
constexpr FStringView SubstrateFrontMaterialName = TEXTVIEW("SubstrateFrontMaterial");
constexpr FStringView SubstrateFrontMaterialFullySimplifiedName = TEXTVIEW("SubstrateFrontMaterialFullySimplified");

// Main implementation struct for the MIR module builder.
struct MIR::Internal::FModuleBuilderImpl
{
	// Public builder interface that owns this implementation.
	MIR::FModuleBuildParams Params;

	// Target module being constructed.
	MIR::FModule* Module;

	// IR value emitter used by expression Build() methods.
	MIR::FEmitter Emitter;

	// Build-scoped sidecar data exposed via FModuleBuilder::UserData().
	FUserData UserData;

	// Receives translation events and populates the target FMaterialInsights.
	MIR::FMetadataBuilder MetadataBuilder;

	// Preshader manager for CPU-side uniform expressions.
	FPreshaderEmitter Preshader;

	// Semantic analyzer for the IR value graph.
	FValueAnalyzer ValueAnalyzer;

	// Default zero-valued material attributes aggregate.
	MIR::FValue* DefaultMaterialAggregate;

	// Preview expression input for the material editor preview.
	FColorMaterialInput PreviewInput;

	// Bump allocator for FSubgraphContext instances (stable pointers, bulk deallocation).
	FMemStackBase ContextAllocator;

	// Root context (no subgraph, no parent), used for top-level expressions.
	FSubgraphContext* RootContext{};

	// Context currently being processed.
	FSubgraphContext* CurrentContext{};

	// Expression build stack, entries from any context interleave naturally.
	TArray<TPair<UMaterialExpression*, FSubgraphContext*>> ExpressionStack;

	// Depth-first build state for each (expression, context) the builder has encountered.
	// Queued vs Building lets us tell a not-yet-visited stack entry apart from a true ancestor:
	// only Building entries are currently inside Build, so only those flag real cycles.
	enum class EExpressionBuildState : uint8
	{
		Queued,   // On the stack, BuildTopMaterialExpression has not entered Build yet
		Building, // BuildTopMaterialExpression has entered Build; dependencies still resolving
		Built,    // Build() ran to completion, output values bound
	};
	TMap<TPair<UMaterialExpression*, FSubgraphContext*>, EExpressionBuildState> ExpressionStates;

	// Outcome of trying to enqueue an (expression, context) onto the build stack.
	enum class EPushResult : uint8
	{
		Pushed,  // first time we've seen it — now queued at the top of the stack
		Pending, // a sibling input just queued the same dep; wait for it to build
		Cycle,   // we've reached one of our own ancestors — the graph loops back on itself
		Built,   // already done; the value is ready to read from OutputValues
	};

	// Maps expression outputs to their produced IR values, keyed by context.
	TMap<TPair<const FExpressionOutput*, FSubgraphContext*>, MIR::FValue*> OutputValues;

	// Maps an expression output to the source value it was pre-masked from, keyed by context.
	// Used in compatibility profile to honor legacy connection-mask form on source/consumer mask mismatches.
	TMap<TPair<const FExpressionOutput*, FSubgraphContext*>, MIR::FValue*> PreMaskOutputValues;

	// Maps (SubgraphExpression, ParentContext) to the subgraph context for that instantiation.
	TMap<TPair<UMaterialExpression*, FSubgraphContext*>, FSubgraphContext*> SubgraphContexts;

	// Named reroute declarations whose input-wire connection insight has already been recorded.  A declaration is
	// bypassed during translation (usages read Declaration->Input directly) and its node is only built when its own
	// output pin is connected, so the edge feeding it is emitted from a usage instead and deduped across usages here.
	TSet<const UMaterialExpressionNamedRerouteDeclaration*> RerouteDeclarationInsightsRecorded;

	// Substrate material system translator data.
	Substrate::FSubstrateTranslatorData SubstrateTranslatorData;

	// Wires UserData to the builder's allocator; other members default-initialize.
	FModuleBuilderImpl(FMemStackBase& Allocator)
	: UserData { Allocator }
	{
	}

	// Sets up everything needed before expression graph traversal can begin.
	void Step_Initialize(MIR::FModule* InModule)
	{
		this->Module = InModule;

		// Setup the Builder implementation
		ValueAnalyzer.MaterialInterface = Params.MaterialInterface;
		ValueAnalyzer.Module = Module;
		ValueAnalyzer.MetadataBuilder = &MetadataBuilder;
		ValueAnalyzer.Insights = Params.TargetInsights;
		ValueAnalyzer.Preshader = &Preshader;
		ValueAnalyzer.bDefaultParametersHalf = Params.bDefaultParametersHalf;

		// Empty the module and set it up
		Module->Empty();
		Module->ShaderPlatform = Params.ShaderPlatform;
		Module->TargetPlatform = Params.TargetPlatform;
		Module->FeatureLevel = Params.FeatureLevel;
		Module->QualityLevel = Params.QualityLevel;
		Module->BlendMode = Params.BlendMode;

		// Declare a entry point to evaluate the vertex stage.
		Module->AddEntryPoint(TEXTVIEW("VertexStage"), MIR::Stage_Vertex, 1);

		// Declare the entry points to evaluate both the pixel and compute stages.
		int32 Num = MaterialAttributesAggregate::GetMaterialProperties().Num();
		Module->AddEntryPoint(TEXTVIEW("PixelStage"), MIR::Stage_Pixel, Num);
		Module->AddEntryPoint(TEXTVIEW("ComputeStage"), MIR::Stage_Compute, Num);

		// Setup the emitter and initialize it
		Emitter.BuilderImpl = this;
		Emitter.bIsPreviewMaterial = Params.bIsPreviewMaterial;
		Emitter.Profile = Params.Profile;
		Emitter.MaterialInterface = Params.MaterialInterface;
		Emitter.BaseMaterial = Params.MaterialInterface->GetBaseMaterial();
		Emitter.Module = Module;
		Emitter.BuildUserDataPtr = &UserData;
		Emitter.StaticParameterSet = Params.StaticParameters;
		Emitter.SubstrateTranslatorData = &SubstrateTranslatorData;
		Emitter.MetadataBuilder = &MetadataBuilder;
		MetadataBuilder.Setup(Params.TargetInsights);

		// Root scope for values emitted at the material level.
		RootContext = FSubgraphContext::Create(ContextAllocator, nullptr, NAME_None, nullptr, 0, {});
		CurrentContext = RootContext;
		MetadataBuilder.OnSubgraphContextCreated(RootContext, nullptr, nullptr);
		MetadataBuilder.OnEnteredExpression(nullptr, RootContext);

		Emitter.Initialize();

		// Create an IR value to hold the material attributes aggregate default
		DefaultMaterialAggregate = Emitter.Aggregate(MaterialAttributesAggregate::Get());

		// Set the preview input expression pin
		if (Params.PreviewExpression)
		{
			PreviewInput.Connect(Params.PreviewOutputIndex, Params.PreviewExpression);
		}


		// SUBSTRATE INITIALIZATION

		// Setup Substrate translator data to process the Substrate tree and simplification.
		FSubstrateCompilationConfig* SubstrateCompilationConfig = nullptr;	// SUBSTRATE_TODO: forward SubstrateCompilationConfig from compilation step to make substrate tab simplification preview work.
		if (SubstrateCompilationConfig)
		{
			SubstrateTranslatorData.SubstrateCompilationConfig = *SubstrateCompilationConfig;
		}
		SubstrateTranslatorData.Initialize(Params.MaterialInterface, Module->CompilationOutput, nullptr, &Emitter);

		FMaterialShadingModelField MaterialShadingModels;
		// If the material gets its shading model from material expressions and we have compiled one or more shading model expressions already, 
		// then use that shading model field instead. It's the most optimal set of shading models
		if (Params.MaterialInterface->IsShadingModelFromMaterialExpression())
		{
			// This also correctly fetches all shading models form the graphs since material rebuild the "ShadingModels" field.
			// SUBSTRATE_TODO It would be better to use Module->ShadingModelsFromCompilation gathered from the graph using static evaluation/switches but it is evaluated later.
			MaterialShadingModels = Params.MaterialInterface->GetShadingModels();
		}
		else
		{
			MaterialShadingModels = Params.MaterialInterface->GetShadingModels();
			UMaterialInterface::FilterOutPlatformShadingModels(Module->ShaderPlatform, MaterialShadingModels);
		}

		bool bDoClearFunctionStack = false;

		UMaterialExpression* MaterialGraphNodePreviewExpression = nullptr; // SUBSTRATE_TODO: per-node preview not yet implemented for MIR
		SubstrateTranslatorData.ProcessSubstrateTreeAndTopology(MaterialShadingModels, MaterialGraphNodePreviewExpression, bDoClearFunctionStack);
	}

	// Main build loop, converts the material expression graph into IR values.
	bool Step_BuildMaterialExpressionsToIRGraph()
	{
		// Identify the material property output pins and push their value-producing
		// expressions onto the expression stack to start crawling from them.
		PushRootExpressionDependencies();

		do
		{
			while (!ExpressionStack.IsEmpty())
			{
				FMemMark MemMark { FMemStack::Get() };
				BuildTopMaterialExpression();
			}

			// Re-seeds root dependencies after each drain because DeclareSubgraph may have registered
			// new subgraph contexts that change how root inputs resolve (two-pass resolution).
			CurrentContext = RootContext;
			PushRootExpressionDependencies();
		}
		while (Module->IsValid() && !ExpressionStack.IsEmpty());

		return Module->IsValid();
	}
	
	// Seeds the expression stack with the expressions linked to final material outputs.
	void PushRootExpressionDependencies()
	{
		// If we are processing from the Material Attributes output node, push that dependency here.
		if (Params.MaterialInterface->GetMaterial()->bUseMaterialAttributes)
		{
			FMaterialInputDescription Input;
			GetExpressionInputDescription(MP_MaterialAttributes, Input);
			RequestInputValue(Input.Input);
		}
		else
		{
			// Otherwise iterate over each individual material attribute pin and push its connected expression as a dependency.
			for (EMaterialProperty Property : MaterialAttributesAggregate::GetMaterialProperties())
			{
				// Ignore deactivated properties.
				if (!PropertyIsActiveInMaterial(Property))
				{
					continue;
				}

				// Read the material input associated to this property
				FMaterialInputDescription Input;
				GetExpressionInputDescription(Property, Input);

				// Push the connected expression to this material attribute input as a dependency, if any.
				RequestInputValue(Input.Input);
			}
		}

		// Push the custom output expressions to the dependency queue too.
		// Note: unfortunately the vertex interpolator expression derives from custom output (even if it isn't a custom output)
		// 	     as an artifact of the old translator. We're only interested in actual custom outputs, as vertex interpolators are
		//       handled differently. When the old translator is removed, make UMaterialExpressionVertexInterpolator a simple UMaterialExpression.
		for (UMaterialExpressionCustomOutput* Expression : Params.CustomOutputExpressions)
		{
			if (!Cast<UMaterialExpressionVertexInterpolator>(Expression))
			{
				PushDependencyOnStack(Expression, CurrentContext);
			}
		}
	}

	// Produces the Substrate front material custom output, then re-processes BSDFs for the fully-simplified pass.
	bool Step_BuildSubstrateFrontMaterialOutput()
	{
		// Emissions in this step are synthesized by the translator; attribute them at root.
		Emitter.Expression = nullptr;
		CurrentContext = RootContext;
		MetadataBuilder.OnEnteredExpression(/*OriginExpression*/ nullptr, RootContext);
		
		// Helper to retrieve the resolved FrontMaterial IR value via RequestInputValue, which can resolve through subgraph expressions.
		auto GetFrontMaterialValue = [this]() -> MIR::FValue*
		{
			FMaterialInputDescription FrontMaterialInputDesc;
			GetExpressionInputDescription(MP_FrontMaterial, FrontMaterialInputDesc);
			TOptional<MIR::FValue*> ValueOpt = RequestInputValue(FrontMaterialInputDesc.Input);
			return ValueOpt.IsSet() ? ValueOpt.GetValue() : nullptr;
		};

		if (SubstrateTranslatorData.FrontMaterialExpr)
		{
			// FrontMaterial may not have been built yet.
			// PushRootExpressionDependencies() skips individual properties when bUseMaterialAttributes is true.
			{
				FMaterialInputDescription MaterialInputDesc;
				GetExpressionInputDescription(MP_FrontMaterial, MaterialInputDesc);
				if (!RequestInputValue(MaterialInputDesc.Input).IsSet())
				{
					// Drain the stack seeded by RequestInputValue above.
					while (!ExpressionStack.IsEmpty() && Module->IsValid())
					{
						FMemMark MemMark{ FMemStack::Get() };
						BuildTopMaterialExpression();
					}
				}
			}

			// Save the FrontMaterial to a custom output.
			MIR::FValueRef SubstrateFrontMaterial = MIR::FValueRef(GetFrontMaterialValue());
			Emitter.SetCustomOutputs(SubstrateFrontMaterialName, { &SubstrateFrontMaterial, 1 }, MIR::EMaterialOutputFrequency::PerPixel);
		}

		// Un-mark Substrate BSDF nodes so they can be re-processed for the fully simplified pass.
		bool bNeedSubstrateExpressionProcessing = false;
		{
			// Collect entries to un-mark (can't modify TMap while iterating)
			TArray<TPair<UMaterialExpression*, FSubgraphContext*>> ToUnmark;
			for (const TPair<TPair<UMaterialExpression*, FSubgraphContext*>, EExpressionBuildState>& Entry : ExpressionStates)
			{
				if (Entry.Value == EExpressionBuildState::Built && Entry.Key.Key->IsA(UMaterialExpressionSubstrateBSDF::StaticClass()))
				{
					ToUnmark.Add(Entry.Key);
					bNeedSubstrateExpressionProcessing = SubstrateTranslatorData.FrontMaterialExpr != nullptr;
				}
			}
			for (const TPair<UMaterialExpression*, FSubgraphContext*>& Entry : ToUnmark)
			{
				ExpressionStates.Remove(Entry);
			}
		}

		// Process the graph once again to generate IR for the FullySimplifiedFrontMaterial output.
		if (bNeedSubstrateExpressionProcessing)
		{
			SubstrateTranslatorData.CurrentSubstrateCompilationContext = Substrate::ESubstrateCompilationContext::SCC_FullySimplified;

			// Clear the expression stack and re-enqueue the front material expression. If it was
			// un-marked above (BSDF case), PushDependencyOnStack pushes it as Queued; otherwise
			// the existing Built marker remains and the loop below is a no-op.
			ExpressionStack.Reset();
			CurrentContext = RootContext;
			PushDependencyOnStack(SubstrateTranslatorData.FrontMaterialExpr, RootContext);

			while (!ExpressionStack.IsEmpty())
			{
				FMemMark MemMark { FMemStack::Get() };
				BuildTopMaterialExpression();
			}

			if (SubstrateTranslatorData.CurrentSubstrateCompilationContext == Substrate::ESubstrateCompilationContext::SCC_FullySimplified)
			{
				// Save the output to the FrontMaterial, now fully simplified, to the custom output representing fully simplified.
				MIR::FValueRef SubstrateFullySimplified = MIR::FValueRef(GetFrontMaterialValue());
				Emitter.SetCustomOutputs(SubstrateFrontMaterialFullySimplifiedName, { &SubstrateFullySimplified, 1 }, MIR::EMaterialOutputFrequency::PerPixel);

				SubstrateTranslatorData.CurrentSubstrateCompilationContext = Substrate::ESubstrateCompilationContext::SCC_Default;
			}
		}
		else if (SubstrateTranslatorData.FrontMaterialExpr)
		{
			// No BSDF nodes to re-process. Use the default value for the fully simplified output too.
			MIR::FValueRef Fallback = MIR::FValueRef(GetFrontMaterialValue());
			Emitter.SetCustomOutputs(SubstrateFrontMaterialFullySimplifiedName, { &Fallback, 1 }, MIR::EMaterialOutputFrequency::PerPixel);
		}

		// SubstrateFrontMaterial must always be registered when Substrate is enabled. 
		// Because GeneratePixelInputInitializerHLSLCode() unconditionally references it.
		// Fall back to a default slab when no FrontMaterial or hidden conversion provided one.
		if (SubstrateTranslatorData.bSubstrateEnabled
			&& !SubstrateTranslatorData.FrontMaterialExpr
			&& !SubstrateTranslatorData.bMaterialUsesRootNodeToSubstrateHiddenConversion)
		{
			MIR::FValueRef DefaultSlab = Emitter.SubstrateDefaultSlab();
			Emitter.SetCustomOutputs(SubstrateFrontMaterialFullySimplifiedName, { &DefaultSlab, 1 }, MIR::EMaterialOutputFrequency::PerPixel);
			Emitter.SetCustomOutputs(SubstrateFrontMaterialName, { &DefaultSlab, 1 }, MIR::EMaterialOutputFrequency::PerPixel);
		}

		return Module->IsValid();
	}

	// Builds one expression from the top of the stack, or defers if its dependencies aren't ready.
	void BuildTopMaterialExpression()
	{
		static const FName OnDemandInputRequestName(TEXT("MIR_OnDemandInputRequest"));

		const auto& Top = ExpressionStack.Last();
		Emitter.Expression = Top.Key;
		CurrentContext = Top.Value;
		MetadataBuilder.OnEnteredExpression(Top.Key, Top.Value);

		// Built means this is a stale duplicate, pop and bail. Otherwise transition Queued to
		// Building on first visit, marking the expression as a real ancestor for cycle detection.
		// Building means we're resuming after a deferral and continue as-is.
		EExpressionBuildState TopState;
		if (MIR::Find(ExpressionStates, { Emitter.Expression, CurrentContext }, TopState))
		{
			if (TopState == EExpressionBuildState::Built)
			{
				ExpressionStack.Pop(EAllowShrinking::No);
				return;
			}
			if (TopState == EExpressionBuildState::Queued)
			{
				ExpressionStates.Add({ Emitter.Expression, CurrentContext }, EExpressionBuildState::Building);
			}
		}

		// Set the current expression to the emitter
		Emitter.State = MIR::FEmitter::EState::None;
		Emitter.bExpressionRequestsInputsOnDemand = Emitter.Expression->GetClass()->HasMetaData(OnDemandInputRequestName);

		// Auto-request all inputs unless the expression opts out via MIR_OnDemandInputRequest meta flag.
		if (!Emitter.bExpressionRequestsInputsOnDemand)
		{
			for (FExpressionInputIterator It { Emitter.Expression }; It; ++It)
			{
				RequestInputValue(It.Input);
			}

			// If top expression on the stack changed, some new dependency was pushed. Defer.
			if (ExpressionStack.Last().Key != Emitter.Expression || ExpressionStack.Last().Value != CurrentContext)
			{
				return;
			}
		}

		UpdateSubstrateNodeIdentifierStack();

		// Invoke the expression build function. This will perform semantic analysis, error reporting and
		// emit IR values for its outputs (which will flow into connected expressions inputs).
		Emitter.Expression->Build(Emitter);

		// If the expression has a pending dependency, defer building it.
		if (Emitter.State == MIR::FEmitter::EState::Pending)
		{
			return;
		}
		else if (Emitter.State == MIR::FEmitter::EState::Error)
		{
			// Backfill any output the Build() call didn't bind with poison, so downstream expressions
			// see a poisoned input rather than a null one. This propagates the error through the graph.
			for (FExpressionOutput& Output : Emitter.Expression->GetOutputs())
			{
				OutputValues.FindOrAdd({ &Output, CurrentContext }, MIR::FPoison::Get());
			}
		}
		else
		{
			// Populate the insight information about this expression pins.
			PushExpressionConnectionInsights(Emitter.Expression);
		}

		// Take the top expression out of the stack as ready for analysis. Also mark it as built
		// (overwrites the Building entry created when the expression first entered this function).
		ExpressionStack.Pop();
		ExpressionStates.Add({ Emitter.Expression, CurrentContext }, EExpressionBuildState::Built);
	}

	// Maintains the Substrate node identity chain needed for unique BSDF GUIDs.
	void UpdateSubstrateNodeIdentifierStack()
	{
		// Build the Substrate expressions unique GUID as if we had a SubstrateTreeStack.
		// It needs to be done each time because expression are appended breath first while we need position Top-1 to be the parent
		if (UMaterialExpressionSubstrateBSDF* NewSubstrateExpr = Cast<UMaterialExpressionSubstrateBSDF>(Emitter.Expression))
		{
			Substrate::FSubstrateCompilationContext& SubstrateCtx = SubstrateTranslatorData.SubstrateCompilationContext[Substrate::ESubstrateCompilationContext::SCC_Default];
			SubstrateCtx.SubstrateNodeIdentifierStack.Reset();

			FSubgraphContext* SearchCtx = CurrentContext;

			UMaterialExpression* TrackedNode = NewSubstrateExpr;
			struct FWalkedTree
			{
				UMaterialExpression* Expression = nullptr;
				uint32 InputIndex = 0;
			};
			TArray<FWalkedTree> WalkedNodeStack;
			// Walk the unified expression stack, filtering entries by the current search context.
			// If WalkedNodeStack is empty then we are only dealing with a single BSDF, otherwise we chain all operator from the BSDF to the root
			for (int32 Index = ExpressionStack.Num() - 1; Index >= 0; Index--)
			{
				UMaterialExpression* Expression = ExpressionStack[Index].Key;
				FSubgraphContext* Context = ExpressionStack[Index].Value;
				if (Context != SearchCtx)
				{
					continue;
				}

				if (UMaterialExpressionSubstrateHorizontalMixing* SubstrateHorizontalExpr = Cast<UMaterialExpressionSubstrateHorizontalMixing>(Expression))
				{
					if (SubstrateHorizontalExpr->Background.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateHorizontalExpr , 0 });
						TrackedNode = SubstrateHorizontalExpr;
					}
					else if (SubstrateHorizontalExpr->Foreground.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateHorizontalExpr , 1 });
						TrackedNode = SubstrateHorizontalExpr;
					}
					// Else, cannot error since it could be another mixing from another branch we never walk from there
				}
				else if (UMaterialExpressionSubstrateConvertToDecal* SubstrateDecalExpr = Cast<UMaterialExpressionSubstrateConvertToDecal>(Expression))
				{
					if (SubstrateDecalExpr->DecalMaterial.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateDecalExpr , 0 });
						TrackedNode = SubstrateDecalExpr;
					}
				}
				else if (UMaterialExpressionSubstrateVerticalLayering* SubstrateVerticalExpr = Cast<UMaterialExpressionSubstrateVerticalLayering>(Expression))
				{
					if (SubstrateVerticalExpr->Top.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateVerticalExpr , 0 });
						TrackedNode = SubstrateVerticalExpr;
					}
					else if (SubstrateVerticalExpr->Base.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateVerticalExpr , 1 });
						TrackedNode = SubstrateVerticalExpr;
					}
				}
				else if (UMaterialExpressionSubstrateAdd* SubstrateAddExpr = Cast<UMaterialExpressionSubstrateAdd>(Expression))
				{
					if (SubstrateAddExpr->A.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateAddExpr , 0 });
						TrackedNode = SubstrateAddExpr;
					}
					else if (SubstrateAddExpr->B.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateAddExpr , 1 });
						TrackedNode = SubstrateAddExpr;
					}
				}
				else if (UMaterialExpressionSubstrateWeight* SubstrateWeightExpr = Cast<UMaterialExpressionSubstrateWeight>(Expression))
				{
					if (SubstrateWeightExpr->A.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateWeightExpr , 0 });
						TrackedNode = SubstrateWeightExpr;
					}
				}
				else if (UMaterialExpressionSubstrateSelect* SubstrateSelectExpr = Cast<UMaterialExpressionSubstrateSelect>(Expression))
				{
					if (SubstrateSelectExpr->A.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateSelectExpr , 0 });
						TrackedNode = SubstrateSelectExpr;
					}
					else if (SubstrateSelectExpr->B.GetTracedInput().Expression == TrackedNode)
					{
						WalkedNodeStack.Push( { SubstrateSelectExpr , 1 });
						TrackedNode = SubstrateSelectExpr;
					}
				}
				else if (UMaterialExpressionFunctionOutput* FunctionOutput = Cast<UMaterialExpressionFunctionOutput>(Expression))
				{
					// We need to select another context
					if (SearchCtx->SubgraphExpression == nullptr)
					{
						break; // we are done
					}
					else
					{
						// Update the tracked node to the subgraph expression and search in the parent context
						TrackedNode = SearchCtx->SubgraphExpression;
						SearchCtx = SearchCtx->Parent;
					}
				}
			}

			// Now update the stack on the context
			SubstrateCtx.SubstrateNodeIdentifierStack.Push(FGuid(0x7AEE, 0xBAD, 0xDEAD, 0xBEEF));
			for (int32 Index = WalkedNodeStack.Num() - 1; Index >= 0; Index--)
			{
				FWalkedTree& SubstrateExpr = WalkedNodeStack[Index];

				// Create an md5 hash for the parent, its input pin index and current node to represent the path.
				uint32 IntputHashBuffer[9];
				FGuid PreviousNodeGuid = SubstrateCtx.SubstrateNodeIdentifierStack.Top();
				FGuid NodeGuid = SubstrateExpr.Expression->MaterialExpressionGuid;
				IntputHashBuffer[0] = PreviousNodeGuid.A;
				IntputHashBuffer[1] = PreviousNodeGuid.B;
				IntputHashBuffer[2] = PreviousNodeGuid.C;
				IntputHashBuffer[3] = PreviousNodeGuid.D;
				IntputHashBuffer[4] = SubstrateExpr.InputIndex;
				IntputHashBuffer[5] = NodeGuid.A;
				IntputHashBuffer[6] = NodeGuid.B;
				IntputHashBuffer[7] = NodeGuid.C;
				IntputHashBuffer[8] = NodeGuid.D;

				uint32 OutputHashBuffer[] { 0, 0, 0, 0 };
				FMD5 IdentifierStringHash;
				IdentifierStringHash.Update((uint8*)IntputHashBuffer, sizeof(IntputHashBuffer));
				IdentifierStringHash.Final((uint8*)&OutputHashBuffer);

				SubstrateCtx.SubstrateNodeIdentifierStack.Push(FGuid(OutputHashBuffer[0], OutputHashBuffer[1], OutputHashBuffer[2], OutputHashBuffer[3]));
			}

			// Simply copy for now to the fully simplified as it should be the same. SUBSTRATE_TODO: simplify, move the stack onto the SubstrateTranslatorData instead of context.
			check(Substrate::ESubstrateCompilationContext::SCC_MAX == 2);
			SubstrateTranslatorData.SubstrateCompilationContext[Substrate::ESubstrateCompilationContext::SCC_FullySimplified].SubstrateNodeIdentifierStack = SubstrateTranslatorData.SubstrateCompilationContext[Substrate::ESubstrateCompilationContext::SCC_Default].SubstrateNodeIdentifierStack;
		}
	}
	
	// Resolves the value for a given expression input. If the expression has declared a subgraph
	// scope (via Subgraph), resolves through to the mapped inner expression in the
	// subgraph context. Pushes unbuilt dependencies and returns an empty TOptional (caller should
	// defer). Returns TOptional with the value (possibly nullptr for disconnected inputs) when
	// available.
	TOptional<MIR::FValue*> RequestInputValue(const FExpressionInput* Input)
	{
		if (!Input->Expression)
		{
			return nullptr;
		}

		UMaterialExpression* Expression = Input->Expression;
		int32 CurrentOutputIndex = Input->GetConnectedOutputIndex();
		FExpressionOutput* Output = Expression->GetOutput(CurrentOutputIndex);
		FSubgraphContext* Context = CurrentContext;

		// Resolve through possible chain of registered subgraph scopes. A single expression may be the entry point of a nested subgraph.
		// Without iteratation here the second level would appear as a built expression with no output value. That would cause the build loop to stop too early.
		FSubgraphContext* SubgraphCtx;
		while (MIR::Find(SubgraphContexts, { Expression, Context }, SubgraphCtx))
		{
			if (CurrentOutputIndex >= SubgraphCtx->NumOutputs)
			{
				// Subgraph scope exists but output index is out of range, stale connection.
				Emitter.Errorf(TEXT("Subgraph expression '%s': invalid output index %d."), *Expression->GetName(), CurrentOutputIndex);
				break;
			}
			const MIR::FSubgraphOutputMapping& OutputMapping = SubgraphCtx->Outputs[CurrentOutputIndex];
			if (!OutputMapping.Expression)
			{
				break;
			}
			Expression         = OutputMapping.Expression;
			Output             = OutputMapping.Expression->GetOutput(OutputMapping.OutputIndex);
			Context            = SubgraphCtx;
			CurrentOutputIndex = OutputMapping.OutputIndex;
		}

		switch (PushDependencyOnStack(Expression, Context))
		{
			case EPushResult::Cycle:
				Internal::ReportError(Module, Expression, Context, FString::Printf(TEXT("Loop detected in material expression graph involving this expression. Cycle: %s"), *FormatCycle(Expression, Context)));
				return MIR::FPoison::Get();

			case EPushResult::Built:
			{
				MIR::FValue** ValuePtr = OutputValues.Find({Output, Context});
				MIR::FValue* Value = ValuePtr ? *ValuePtr : nullptr;

				if (Emitter.IsCompatibilityProfile())
				{
					Value = ApplyLegacyComponentMask(Input, Output, Context, Value);
				}

				return Value;
			}

			default:
				return {};
		}
	}

	// Compatibility profile only: honor the legacy connection-mask form.
	// When Input->Mask is set with MaskR/G/B/A flags that mismatch the connected output's natural mask
	// flags, the asset was serialized with a stale mask (see VER_UE4_FIX_REFRACTION_INPUT_MASKING).
	// Legacy translation applies the input mask AFTER resolving OutputIndex against the upstream value.
	// MIR pre-masks at producer time, so to mirror legacy we re-fetch the unmasked source and apply
	// Input->Mask as a swizzle. Returns the remapped value when the legacy mask applies, or the
	// original value otherwise.
	MIR::FValue* ApplyLegacyComponentMask(FExpressionInput const* Input, FExpressionOutput const* Output, FSubgraphContext* Context, MIR::FValue* Value)
	{
		if (!Value || !Output || Input->Mask == 0)
		{
			return Value;
		}

		const bool bMatchesNaturalMask =
			Output->Mask == Input->Mask &&
			Output->MaskR == Input->MaskR &&
			Output->MaskG == Input->MaskG &&
			Output->MaskB == Input->MaskB &&
			Output->MaskA == Input->MaskA;

		if (bMatchesNaturalMask)
		{
			return Value;
		}

		MIR::FValue** PreMaskValue = PreMaskOutputValues.Find({Output, Context});
		if (!PreMaskValue)
		{
			return Value;
		}

		MIR::FSwizzleMask SwizzleMask{(bool)Input->MaskR, (bool)Input->MaskG, (bool)Input->MaskB, (bool)Input->MaskA};
		if (SwizzleMask.NumComponents <= 0)
		{
			return Value;
		}

		// Guard against a pathological producer that registered a value too narrow
		// for the requested channels, which would produce a poison value out of Swizzle.
		int32 MaxComponentIndex = 0;
		for (int32 SwizzleIndex = 0; SwizzleIndex < SwizzleMask.NumComponents; ++SwizzleIndex)
		{
			MaxComponentIndex = FMath::Max(MaxComponentIndex, (int32)SwizzleMask.Components[SwizzleIndex]);
		}
		const TOptional<MIR::FPrimitive> PreMaskPrimitive = (*PreMaskValue)->Type.AsPrimitive();
		if (PreMaskPrimitive && PreMaskPrimitive->NumComponents() > MaxComponentIndex)
		{
			return Emitter.Swizzle(MIR::FValueRef{*PreMaskValue, Input}, SwizzleMask);
		}
		return Value;
	}

	// Registers the current expression as a subgraph with its own scope.
	void DeclareSubgraph(FName Name, int32 NumInputs, TConstArrayView<MIR::FSubgraphOutputMapping> Outputs, FMaterialParameterInfo const& ParameterOwner = FMaterialParameterInfo{})
	{
		FSubgraphContext* Ctx = FSubgraphContext::Create(ContextAllocator, Emitter.Expression, Name, CurrentContext, NumInputs, Outputs, ParameterOwner);
		SubgraphContexts.Add({Emitter.Expression, CurrentContext}, Ctx);
		MetadataBuilder.OnSubgraphContextCreated(Ctx, CurrentContext, Emitter.Expression);
	}

	// Returns the parameter owner of the nearest ancestor subgraph context with a non-global association,
	// or a default GlobalParameter FMaterialParameterInfo if no layer/blend scope is active.
	FMaterialParameterInfo GetCurrentParameterOwner() const
	{
		for (FSubgraphContext const* Ctx = CurrentContext; Ctx; Ctx = Ctx->Parent)
		{
			if (Ctx->ParameterOwner.Association != EMaterialParameterAssociation::GlobalParameter)
			{
				return Ctx->ParameterOwner;
			}
		}
		return FMaterialParameterInfo{};
	}

	// Fetches the value from the subgraph expression's input pin at the given index, resolving in the parent scope.
	TOptional<MIR::FValue*> RequestSubgraphInputValue(int32 InputIndex)
	{
		FSubgraphContext* SubgraphCtx = CurrentContext;
		if (!SubgraphCtx->SubgraphExpression)
		{
			return nullptr; // Not inside a subgraph scope.
		}

		const FExpressionInput* SubgraphInput = SubgraphCtx->SubgraphExpression->GetInput(InputIndex);
		if (!SubgraphInput)
		{
			return nullptr; // Invalid index.
		}

		// Request the value in the parent scope.
		CurrentContext = SubgraphCtx->Parent;
		TOptional<MIR::FValue*> Result = RequestInputValue(SubgraphInput);
		CurrentContext = SubgraphCtx;

		// Push a parent-side connection insight so the edge into the subgraph expression gets colored.
		// Only for top-level subgraphs (parent is root), and only once per input (tracked via bitfield).
		if (SubgraphCtx->Parent == RootContext && Result.IsSet() && Result.GetValue() && SubgraphInput->Expression)
		{
			// Test and set the bit for this input to avoid pushing duplicate insights
			// when multiple inner expressions consume the same subgraph input.
			uint64& BitFieldPage = SubgraphCtx->InputInsightsBitField[InputIndex / 64];
			int32 BitFieldPageOffset = InputIndex % 64;
			if ((BitFieldPage & (1ull << BitFieldPageOffset)) == 0)
			{
				BitFieldPage |= (1ull << BitFieldPageOffset);
				MetadataBuilder.OnConnection(SubgraphCtx->SubgraphExpression, InputIndex, SubgraphInput->Expression, SubgraphInput->OutputIndex, Result.GetValue());
			}
		}

		return Result;
	}

	// Formats the cycle as a callstack: error Expression, then its consumers walked outward, closed back on the target.
	FString FormatCycle(UMaterialExpression* CycleTarget, FSubgraphContext* CycleTargetContext)
	{
		auto FormatExpressionLine = [](int32 CycleIndex, UMaterialExpression* Expr, FSubgraphContext* Ctx) -> FString
		{
			const int32 ChopCount = FCString::Strlen(TEXT("MaterialExpression"));
			const FString& ClassName = Expr->GetClass()->GetName();
			FString Line = FString::Printf(TEXT("[%d] %s"), CycleIndex, *ClassName + ChopCount);

			TArray<const FSubgraphContext*, TInlineAllocator<8>> Chain;
			for (const FSubgraphContext* C = Ctx; C; C = C->Parent)
			{
				if (C->SubgraphExpression)
				{
					Chain.Add(C);
				}
			}

			if (!Chain.IsEmpty())
			{
				Line.Append(TEXT(" (CalledFrom: "));
				for (int32 i = Chain.Num() - 1; i >= 0; --i)
				{
					if (i != Chain.Num() - 1)
					{
						Line.Append(TEXT(" -> "));
					}
					const FSubgraphContext* C = Chain[i];
					Line.Append(C->Name.IsNone() ? C->SubgraphExpression->GetName() : C->Name.ToString());
				}
				Line.Append(TEXT(")"));
			}
			return Line;
		};

		int32 TargetIndex = INDEX_NONE;
		for (int32 Index = 0; Index < ExpressionStack.Num(); ++Index)
		{
			if (ExpressionStack[Index].Key == CycleTarget && ExpressionStack[Index].Value == CycleTargetContext)
			{
				TargetIndex = Index;
				break;
			}
		}

		int32 CycleIndex = 0;
		FString Result = TEXT("\n");
		Result.Append(FormatExpressionLine(CycleIndex++, CycleTarget, CycleTargetContext));

		if (TargetIndex == INDEX_NONE)
		{
			return Result;
		}

		// Only Building entries are real ancestors; Queued entries are siblings on the stack.
		for (int32 Index = ExpressionStack.Num() - 1; Index > TargetIndex; --Index)
		{
			EExpressionBuildState State;
			if (MIR::Find(ExpressionStates, ExpressionStack[Index], State) && State == EExpressionBuildState::Building)
			{
				Result.Append(TEXT("\n"));
				Result.Append(FormatExpressionLine(CycleIndex++, ExpressionStack[Index].Key, ExpressionStack[Index].Value));
			}
		}

		Result.Append(TEXT("\n"));
		Result.Append(FormatExpressionLine(CycleIndex, CycleTarget, CycleTargetContext));
		return Result;
	}

	// Enqueues (Expression, Context) for building if it isn't already known, and classifies the
	// result for the caller, distinguishing already-built deps, ancestors (cycles), and fresh
	// pushes. A Queued entry deep in the stack is re-pushed so it surfaces before the caller
	// resumes; only Building entries represent true ancestors.
	EPushResult PushDependencyOnStack(UMaterialExpression* Expression, FSubgraphContext* Context)
	{
		TPair<UMaterialExpression*, FSubgraphContext*> Key{ Expression, Context };
		EExpressionBuildState State;
		if (MIR::Find(ExpressionStates, Key, State))
		{
			if (State == EExpressionBuildState::Built)
			{
				return EPushResult::Built;
			}
			if (State == EExpressionBuildState::Building)
			{
				// True ancestor, currently inside Build above us on the stack.
				return EPushResult::Cycle;
			}
			// Queued: already pending on the stack but not yet entered.
			if (!ExpressionStack.IsEmpty() && ExpressionStack.Last() == Key)
			{
				// Already at the top, a sibling input request just pushed it.
				return EPushResult::Pending;
			}
			// Lower in the stack (pushed by an earlier sibling of an ancestor). Push a duplicate
			// so it becomes the new top and gets processed before we resume; the older entry is
			// reaped when it next reaches the top, by which point its state will be Built.
			ExpressionStack.Push(Key);
			return EPushResult::Pushed;
		}
		ExpressionStates.Add(Key, EExpressionBuildState::Queued);
		ExpressionStack.Push(Key);
		return EPushResult::Pushed;
	}

	// Bridges the expression graph to the shader, assigns built values to material output properties.
	bool Step_EmitSetMaterialPropertyInstructions()
	{
		// Emissions in this step are synthesized by the translator; attribute them at root.
		Emitter.Expression = nullptr;
		CurrentContext = RootContext;
		MetadataBuilder.OnEnteredExpression(nullptr, RootContext);

		// First, if the material is flagged to use the material attributes aggregate, read its value now
		// so that we can extract its individual attributes later.
		MIR::FValue* MaterialAttributesValue = nullptr;
		if (Emitter.BaseMaterial->bUseMaterialAttributes)
		{
			FMaterialInputDescription InputDesc;
			GetExpressionInputDescription(MP_MaterialAttributes, InputDesc);

			// Fetch the value from the material attributes input.
			MaterialAttributesValue = RequestInputValue(InputDesc.Input).Get(nullptr);
			if (!MaterialAttributesValue)
			{
				MaterialAttributesValue = DefaultMaterialAggregate;
			}

			// Make sure a valid value is present and it is of the correct type.
			check(!MaterialAttributesValue->IsPoison());
			
			if (!MaterialAttributesValue->Type.AsAggregate() || MaterialAttributesValue->Type.AsAggregate() != MaterialAttributesAggregate::Get())
			{
				Module->AddError(nullptr, FString::Printf(TEXT("Expression connected to the MaterialAttributes material output does is not a MaterialAttributes value (it is a '%s' instead)."), *MaterialAttributesValue->Type.GetSpelling()));
			}

			// Push insight for the MaterialAttributes connection itself so the edge colorizes.
			MetadataBuilder.OnConnection(Params.MaterialInterface->GetMaterial(), (int32)MP_MaterialAttributes, InputDesc.Input->Expression, InputDesc.Input->OutputIndex, MaterialAttributesValue);
		}

		for (EMaterialProperty Property : MaterialAttributesAggregate::GetMaterialProperties())
		{
			// Skip CustomizedUV slots that aren't enabled as there is no output to emit for these.
			if (Property >= MP_CustomizedUVs0 + Emitter.BaseMaterial->NumCustomizedUVs && Property <= MP_LastCustomizedUVs)
			{
				continue;
			}

			// Get the input description of this material property (input, type, default value, etc).
			FMaterialInputDescription InputDesc;
			GetExpressionInputDescription(Property, InputDesc);

			// This holds the value being set to this property.
			MIR::FValue* PropertyValue = nullptr;

			// Only evaluate expressions for properties that are active for the current blend mode.
			// Inactive properties will skip expression evaluation and leave PropertyValue as nullptr. Then we fall through to the default value path below. 
			// SetMaterialOutput is still emitted so the shader variable is always initialized.
			bool const bIsPropertyActive = (Property == MP_ShadingModel) || Emitter.MaterialInterface->IsPropertyActive(Property);
			if (bIsPropertyActive)
			{
				// If the material attributes value is valid, extract this property attribute from the material attributes aggregate value
				// and manually flow it into the this property material expression input pin.
				if (MaterialAttributesValue)
				{
					PropertyValue = Emitter.Subscript(MaterialAttributesValue, MaterialAttributesAggregate::MaterialPropertyToAttributeIndex(Property));
				}
				else
				{
					// Otherwise grab the value from the individual attribute pin.
					PropertyValue = RequestInputValue(InputDesc.Input).Get(nullptr);
				}
			}
			
			// Determine the value to assign to this material attribute "SetMaterialOutput" instruction
			if (Property == MP_ShadingModel && !Emitter.MaterialInterface->IsShadingModelFromMaterialExpression())
			{
				// Don't use shading model coming from expressions if the material states a shading model explicitly, intead of setting it "FromMaterialExpression".
				PropertyValue = Emitter.ConstantInt(Emitter.MaterialInterface->GetShadingModels().GetFirstShadingModel());
			}
			else if (PropertyValue)
			{
				// Case when the value to assigne to the material attribute is given.

				// If this property is the emissive color and we're previewing the material, apply gamma correction to the previewed value.
				if (Property == MP_EmissiveColor && PreviewInput.IsConnected())
				{
					MIR::FValue* Zero = Emitter.ConstantZero(MIR::EScalarKind::Float);

					// Get preview expression back into gamma corrected space, as DrawTile does not do this adjustment.
					PropertyValue = Emitter.Pow(Emitter.Max(PropertyValue, Zero), Emitter.ConstantFloat(1.0f / 2.2f));

					// Preview should display scalars as red, so if this is a scalar, create a vector padded with zeroes
					if (PropertyValue->Type.IsScalar())
					{
						PropertyValue = Emitter.Vector3(PropertyValue, Zero, Zero);
					}
				}
				else if (Property == MP_FrontMaterial)
				{
					// FrontMaterial must receive a SubstrateData value.
					if (!PropertyValue->Type.IsSubstrateData())
					{
						Emitter.Error(PropertyValue, TEXT("FrontMaterial must receive a SubstrateData value. Connect a Substrate BSDF node to this input."));
						PropertyValue = Emitter.SubstrateDefaultSlab();
					}
				}
				else
				{
					// If a value is flowing in through the connection, cast it to this material attribute type and assign it.
					MIR::FType OutputArgType = MIR::FType::FromShaderType(InputDesc.Type);
					PropertyValue = Emitter.Cast(PropertyValue, OutputArgType);
				}
			}
			else if (IsMaterialPropertyCustomizedUV(Property))
			{
				// To keep backwards compatibility with the old translator, a CustomUV attribute pin with no given value
				// does not default to (0,0) (as it should) but to the uncustomized texture coordinate. If we find a customized UV
				// attribute with no value, simply don't emit it entirely. This will default to the default texture coordinates.
				continue;
			}
			else if (Property == MP_FrontMaterial && PropertyValue == nullptr && SubstrateTranslatorData.bMaterialUsesRootNodeToSubstrateHiddenConversion)
			{
				// SUBSTRATE_TODO Explain this case
				PropertyValue = BuildSubstrateFrontMaterialIRFromRootNodeHiddenConversion();
			}
			else if (Property != MP_Normal && InputDesc.bUseConstant && UE::MaterialTranslatorUtils::IsValidPropertyForInlineConst(Property))
			{
				// If non-Normal input is marked to use constant, assign this output to the specified constant value.
				// The Normal attribute should never use the constant as they have special default values.
				PropertyValue = Emitter.ConstantFromShaderValue(InputDesc.ConstantValue);
			}
			else
			{
				// Otherwise, fallback to assigning this material output to its default value.
				PropertyValue = Emitter.Subscript(DefaultMaterialAggregate, MaterialAttributesAggregate::MaterialPropertyToAttributeIndex(Property));
			}
			
			// Quit if some error occurred in the operations above.
			if (!Module->IsValid())
			{
				return false;
			}

			// The value being set to this material output is now valid.
			check(PropertyValue);

			// Add support for lerp to selection color for PC development builds.
			if (Property == MP_EmissiveColor &&
				Params.MaterialInterface->GetMaterial()->MaterialDomain != MD_Volume &&
				UE::MaterialTranslatorUtils::IsDevelopmentFeatureEnabled(NAME_SelectionColor, Module->GetShaderPlatform(), Params.MaterialInterface->GetMaterial()))
			{
				MIR::FValue* SelectionColor = Emitter.NamedPrimitiveUniform(NAME_SelectionColor, Emitter.ConstantFloat4(UE::Math::TVector4<float>{ 0.f, 0.f, 0.f, 0.f }));
				PropertyValue = Emitter.Lerp(PropertyValue, Emitter.Swizzle(SelectionColor, MIR::FSwizzleMask::XYZ()), Emitter.Subscript(SelectionColor, 3));
			}
			// Append refraction depth bias to refraction for translucent and single layer water materials
			else if (Property == MP_Refraction && (IsTranslucentBlendMode(Params.BlendMode) || Params.MaterialInterface->GetShadingModels().HasShadingModel(MSM_SingleLayerWater)))
			{
				MIR::FValueRef RefractionDepthBias = Emitter.NamedPrimitiveUniform(FName(TEXT("RefractionDepthBias")), Emitter.ConstantFloat(Emitter.BaseMaterial->RefractionDepthBias));
				PropertyValue = Emitter.Vector3(Emitter.CastToFloat(PropertyValue, 2), RefractionDepthBias);
			}
			// Pack SubsurfaceColor (float3) with SubsurfaceProfile ID (float1) into float4,
			// matching the old translator's behavior (HLSLMaterialTranslator.cpp:1623-1636).
			else if (Property == MP_SubsurfaceColor)
			{
				MIR::FValueRef ColorRGB = Emitter.Swizzle(PropertyValue, MIR::FSwizzleMask::XYZ());
				MIR::FValueRef ProfileParam = Emitter.CastToFloat(Emitter.NamedPrimitiveUniform(SubsurfaceProfile::GetSubsurfaceProfileParameterName(), Emitter.ConstantFloat(1.0f)), 1);
				PropertyValue = Emitter.Vector4(ColorRGB, ProfileParam);
			}
			
			// Quit if some error occurred in the operations above.
			if (!Module->IsValid())
			{
				return false;
			}

			// Emit the SetMaterialProperty instruction
			MIR::FValue* OutputArg = Emitter.Private_SetMaterialOutput(Property, PropertyValue);

			// Finally, push this connection insight.  Record it against OutputArg (not PropertyValue), which is the
			// output after StageSwitch peeling was applied (pixel or vertex specific output).  This is the value
			// that entry point precision analysis actually occurs on, while the original StageSwitch never gets
			// precision markup set on it.
			MetadataBuilder.OnConnection(Params.MaterialInterface->GetMaterial(), (int32)Property, InputDesc.Input->Expression, InputDesc.Input->OutputIndex, OutputArg);
		}

		if (MaterialAttributesValue)
		{
			EmitMaterialAttributesCustomOutputs(MaterialAttributesValue);
		}

		return Module->IsValid();
	}

	// Emit SetCustomOutputs for custom attributes set on the root MaterialAttributes value.
	// Groups already registered by dedicated UMaterialExpression*CustomOutput nodes take precedence.
	// Sibling slots in a touched group are guaranteed non-null by UMaterialExpressionSetMaterialAttributes::Build,
	// which backfills registered defaults for any siblings the user did not explicitly assign.
	void EmitMaterialAttributesCustomOutputs(MIR::FValue* MaterialAttributesValue)
	{
		// No custom output was assigned anywhere in this build — nothing to emit.
		if (Emitter.CustomAttributesBitmask == 0)
		{
			return;
		}

		TArray<FMaterialCustomOutputAttributeDefinition> CustomAttribs;
		FMaterialAttributeDefinitionMap::GetCustomAttributeList(CustomAttribs);

		// Custom-output slots are the tail of the aggregate, in CustomAttribs order.
		const int32 FirstCustomSlot = MaterialAttributesAggregate::Get()->Attributes.Num() - CustomAttribs.Num();

		// On a composite we can inspect components directly, otherwise fall back to the emitter bitmask.
		MIR::FComposite* Composite = MIR::As<MIR::FComposite>(MaterialAttributesValue);
		auto IsSlotConnected = [&](int32 SlotIndex) -> bool
		{
			return Composite
				? Composite->GetComponents()[SlotIndex] != nullptr
				: (Emitter.CustomAttributesBitmask & (1ull << SlotIndex)) != 0;
		};

		// Each unique ExpressionClass is one custom-output group. Visit each class at most once.
		TArray<UClass*, TInlineAllocator<8>> SeenClasses;
		for (int32 First = 0; First < CustomAttribs.Num(); ++First)
		{
			UClass* GroupClass = CustomAttribs[First].CustomOutputExpressionStaticClass;
			if (!GroupClass || SeenClasses.Contains(GroupClass))
			{
				continue;
			}
			SeenClasses.Add(GroupClass);

			// Pull out the attribs belonging to this group, the max OutputIndex, and whether any slot is connected.
			TArray<int32, TInlineAllocator<4>> GroupIndices;
			int32 MaxOutputIndex = -1;
			bool bAnyConnected = false;
			for (int32 i = First; i < CustomAttribs.Num(); ++i)
			{
				if (CustomAttribs[i].CustomOutputExpressionStaticClass != GroupClass)
				{
					continue;
				}
				GroupIndices.Add(i);
				MaxOutputIndex = FMath::Max(MaxOutputIndex, CustomAttribs[i].OutputIndex);
				bAnyConnected |= IsSlotConnected(FirstCustomSlot + i);
			}
			if (!bAnyConnected)
			{
				continue;
			}

			// FunctionName registration is inconsistent ("GetBentNormal" vs "ClearCoatBottomNormal"), HLSL re-adds "Get".
			FStringView GroupName(CustomAttribs[First].FunctionName);
			if (GroupName.StartsWith(TEXT("Get"), ESearchCase::CaseSensitive))
			{
				GroupName.RightChopInline(3);
			}

			// Defer to dedicated UMaterialExpression*CustomOutput nodes if they already emitted this group.
			bool bAlreadyEmitted = false;
			for (MIR::FModule::FCustomOutputGroup const& Existing : Module->GetCustomOutputGroups())
			{
				if (Existing.Name == GroupName)
				{
					bAlreadyEmitted = true;
					break;
				}
			}
			if (bAlreadyEmitted)
			{
				continue;
			}

			// TTemporaryArray hands back uninitialized memory.
			MIR::TTemporaryArray<MIR::FValueRef> Args{ MaxOutputIndex + 1 };
			Args.Zero();
			EShaderFrequency Frequency = SF_Pixel;
			for (int32 i : GroupIndices)
			{
				FMaterialCustomOutputAttributeDefinition const& Attr = CustomAttribs[i];
				Args[Attr.OutputIndex] = Emitter.Cast(
					Emitter.Subscript(MaterialAttributesValue, FirstCustomSlot + i),
					MIR::FType::FromMaterialValueType(Attr.ValueType));
				Frequency = Attr.ShaderFrequency;
			}

			Emitter.SetCustomOutputs(GroupName, Args,
				Frequency == SF_Vertex
					? MIR::EMaterialOutputFrequency::PerVertex
					: MIR::EMaterialOutputFrequency::PerPixel);
		}
	}

	// Synthesizes a Substrate slab for non-Substrate materials by converting legacy root properties.
	MIR::FValue* BuildSubstrateFrontMaterialIRFromRootNodeHiddenConversion()
	{
		MIR::FValue* FrontMaterialPropertyValue = Emitter.SubstrateDefaultSlab();

		{
			UMaterialInterface* MaterialInterface = SubstrateTranslatorData.GetMaterialInterface();
			UMaterial* BaseMaterial = MaterialInterface ? MaterialInterface->GetMaterial() : nullptr;
			UMaterialEditorOnlyData* EditorOnlyData = BaseMaterial ? BaseMaterial->GetEditorOnlyData() : nullptr;

			// Queue connected root-node inputs and drive the build loop to completion before the BuildCommon calls below read them.
			// PushRootExpressionDependencies() treats a hidden converted material as Substrate (FrontMaterial is the only "active" property).
			auto BuildInputDependencies = [this](TConstArrayView<FExpressionInput*> Inputs)
			{
				for (FExpressionInput* Input : Inputs)
				{
					if (Input && Input->GetTracedInput().Expression)
					{
						RequestInputValue(Input);
					}
				}
				while (!ExpressionStack.IsEmpty() && Module->IsValid())
				{
					FMemMark MemMark{ FMemStack::Get() };
					BuildTopMaterialExpression();
				}
			};

			if (BaseMaterial && BaseMaterial->bUseMaterialAttributes)
			{
				check(false); // SUBSTRATE_TODO
				return FrontMaterialPropertyValue;
				//	// Need to root subsurface profile for the uniform scalar numeric parameter name to be correct.
				//	USubsurfaceProfile* SSSProfile = MaterialInterface ? MaterialInterface->GetSubsurfaceProfileRoot_Internal() : nullptr;
				//	const bool bHasSSS = SSSProfile != nullptr;
				//
				//	return UMaterialExpressionSubstrateConvertMaterialAttributes::CompileCommon(this, 0,
				//		FMaterialAttributeDefinitionMap::GetConnectedMaterialAttributesBitmask(BaseMaterial->GetExpressions()), EditorOnlyData->MaterialAttributes, MaterialInterface->GetShadingModels().GetFirstShadingModel(),
				//		*SubstrateTranslatorData.GetWaterScatteringCoefficients(), *SubstrateTranslatorData.GetWaterAbsorptionCoefficients(), *SubstrateTranslatorData.GetWaterPhaseG(), *SubstrateTranslatorData.GetColorScaleBehindWater(),
				//		bHasSSS, SSSProfile,
				//		*SubstrateTranslatorData.GetClearCoatNormal(), *SubstrateTranslatorData.GetCustomTangent());
			}
			else if (BaseMaterial && (BaseMaterial->MaterialDomain == MD_Surface || BaseMaterial->MaterialDomain == MD_RuntimeVirtualTexture || BaseMaterial->MaterialDomain == MD_DeferredDecal) && EditorOnlyData)
			{
				USubsurfaceProfile* SSSProfile = MaterialInterface ? MaterialInterface->GetSubsurfaceProfileRoot_Internal() : nullptr;
				const bool bHasSSS = SSSProfile != nullptr;
				const bool bHasAnisotropy = EditorOnlyData->Anisotropy.IsConnected();

				BuildInputDependencies({
					&EditorOnlyData->BaseColor, &EditorOnlyData->Specular, &EditorOnlyData->Metallic, &EditorOnlyData->Roughness,
					&EditorOnlyData->EmissiveColor, &EditorOnlyData->Opacity, &EditorOnlyData->SubsurfaceColor,
					&EditorOnlyData->ClearCoat, &EditorOnlyData->ClearCoatRoughness,
					&EditorOnlyData->ShadingModelFromMaterialExpression,
					&EditorOnlyData->Anisotropy, &EditorOnlyData->Normal, &EditorOnlyData->Tangent,
					SubstrateTranslatorData.GetThinTranslucentTransmittanceColor(),
					SubstrateTranslatorData.GetThinTranslucentSurfaceCoverage(),
					SubstrateTranslatorData.GetWaterScatteringCoefficients(),
					SubstrateTranslatorData.GetWaterAbsorptionCoefficients(),
					SubstrateTranslatorData.GetWaterPhaseG(),
					SubstrateTranslatorData.GetColorScaleBehindWater(),
					SubstrateTranslatorData.GetClearCoatNormal(),
					SubstrateTranslatorData.GetCustomTangent(),
				});

				FrontMaterialPropertyValue = UMaterialExpressionSubstrateShadingModels::BuildCommon(Emitter, Emitter.BaseMaterial,
					EditorOnlyData->BaseColor, EditorOnlyData->Specular, EditorOnlyData->Metallic, EditorOnlyData->Roughness, EditorOnlyData->EmissiveColor,
					EditorOnlyData->Opacity, EditorOnlyData->SubsurfaceColor, EditorOnlyData->ClearCoat, EditorOnlyData->ClearCoatRoughness,
					EditorOnlyData->ShadingModelFromMaterialExpression, MaterialInterface->GetShadingModels().GetFirstShadingModel(),
					*SubstrateTranslatorData.GetThinTranslucentTransmittanceColor(), *SubstrateTranslatorData.GetThinTranslucentSurfaceCoverage(),
					*SubstrateTranslatorData.GetWaterScatteringCoefficients(), *SubstrateTranslatorData.GetWaterAbsorptionCoefficients(), *SubstrateTranslatorData.GetWaterPhaseG(), *SubstrateTranslatorData.GetColorScaleBehindWater(),
					bHasAnisotropy, EditorOnlyData->Anisotropy,
					EditorOnlyData->Normal, EditorOnlyData->Tangent,
					*SubstrateTranslatorData.GetClearCoatNormal(), *SubstrateTranslatorData.GetCustomTangent(),
					bHasSSS, SSSProfile,
					EditorOnlyData);
			}
			else if (BaseMaterial && BaseMaterial->MaterialDomain == MD_Volume && EditorOnlyData)
			{
				check(false); // SUBSTRATE_TODO
				return FrontMaterialPropertyValue;
				//	return UMaterialExpressionSubstrateVolumetricFogCloudBSDF::CompileCommon(
				//		this,
				//		EditorOnlyData->BaseColor,
				//		EditorOnlyData->SubsurfaceColor,
				//		EditorOnlyData->EmissiveColor,
				//		EditorOnlyData->AmbientOcclusion,
				//		MaterialInterface->GetShadingModels().HasOnlyShadingModel(MSM_Unlit),
				//		EditorOnlyData);
			}
			else if (BaseMaterial && BaseMaterial->MaterialDomain == MD_LightFunction && EditorOnlyData)
			{
				BuildInputDependencies({ &EditorOnlyData->EmissiveColor });
				FrontMaterialPropertyValue = UMaterialExpressionSubstrateLightFunction::BuildCommon(Emitter, EditorOnlyData->EmissiveColor, EditorOnlyData);
			}
			else if (BaseMaterial && BaseMaterial->MaterialDomain == MD_PostProcess && EditorOnlyData)
			{
				BuildInputDependencies({ &EditorOnlyData->EmissiveColor, &EditorOnlyData->Opacity });
				FrontMaterialPropertyValue = UMaterialExpressionSubstratePostProcess::BuildCommon(Emitter, EditorOnlyData->EmissiveColor, EditorOnlyData->Opacity, EditorOnlyData);
			}
			else if (BaseMaterial && BaseMaterial->MaterialDomain == MD_UI && EditorOnlyData)
			{
				BuildInputDependencies({ &EditorOnlyData->EmissiveColor, &EditorOnlyData->Opacity });
				FrontMaterialPropertyValue = UMaterialExpressionSubstrateUI::BuildCommon(Emitter, EditorOnlyData->EmissiveColor, EditorOnlyData->Opacity, EditorOnlyData);
			}
			else if (BaseMaterial)
			{
				Emitter.Error(TEXT("Substrate could not compile the material."));
				return FrontMaterialPropertyValue;
			}
			// else: MaterialInterface is null (e.g. a material function preview). Fall through to the default slab below.


			// When we are running hidden conversion (bMaterialUsesRootNodeToSubstrateHiddenConversion),
			// We know that we will only ever have a single BSDF and shared local bases. So simply use the same non-fully-simplified as the fully-simplified version of the material too.
			MIR::FValueRef PropertyValueRef = MIR::FValueRef(FrontMaterialPropertyValue);
			Emitter.SetCustomOutputs(SubstrateFrontMaterialFullySimplifiedName, { &PropertyValueRef, 1 }, MIR::EMaterialOutputFrequency::PerPixel);
			Emitter.SetCustomOutputs(SubstrateFrontMaterialName, { &PropertyValueRef, 1 }, MIR::EMaterialOutputFrequency::PerPixel);
			// We also copy the copy the shared local bases structure from within GeneratePixelInputInitializerHLSLCode.
		}

		return FrontMaterialPropertyValue;
	}

	// Records Substrate tree metadata so the shader compiler knows what BSDFs and features are in play.
	void GenerateSubstrateMaterialCompilationOutputAndDefines()
	{
		// Write substrate tree specific code.
		if (SubstrateTranslatorData.bSubstrateEnabled)
		{
			const bool bSubstrateFrontMaterialProvided = Module->IsMaterialPropertyUsed(MP_FrontMaterial);
			const bool bValid = SubstrateTranslatorData.GenerateSubstrateTreeHLSLCode(bSubstrateFrontMaterialProvided);
			Module->SubstrateData.TreeHLSL = SubstrateTranslatorData.SubstrateTreeHLSL;

			// TODO add that back
			// if (!bValid)
			// {
			// 	TranslationResult = EHLSLMaterialTranslatorResult::Failure;
			// 	return;
			// }
		}

		// SUBSTRATE_TODO export context
		ESubstrateMaterialExport SubstrateMaterialExportType = ESubstrateMaterialExport::SME_None;
		ESubstrateMaterialExportContext SubstrateMaterialExportContext = ESubstrateMaterialExportContext::SMEC_Opaque;
		uint8 SubstrateMaterialExportLegacyBlendMode = BLEND_Opaque;

		const bool bOpacityPropertyIsUsed = Module->IsMaterialPropertyUsed(MP_Opacity);
		FString DescriptionStringCommentForDebug;
		Substrate::FSubstrateDefines OutSubstrateDefines;
		SubstrateTranslatorData.GenerateMaterialCompilationOutputAndDefines(
			bOpacityPropertyIsUsed,
			(int32)SubstrateMaterialExportType, (int32)SubstrateMaterialExportContext, (int32)SubstrateMaterialExportLegacyBlendMode,
			DescriptionStringCommentForDebug,
			&OutSubstrateDefines);


		if (SubstrateTranslatorData.bSubstrateEnabled)
		{
			FString HLSLSubstrateTypeString = TEXT("FSubstrateData");	// TODO we would need to abstract that away only when lowering the IR
			SubstrateTranslatorData.GeneratePixelMemberDeclarationHLSLCode(Module->SubstrateData.PixelMembersDeclarationHLSL, HLSLSubstrateTypeString);
			SubstrateTranslatorData.GeneratePixelInputInitializerHLSLCode(Module->SubstrateData.PixelInputInitializerValuesHLSL);
			SubstrateTranslatorData.GeneratePixelNormalInitializerHLSLCode(Module->SubstrateData.PixelInputInitializerValuesHLSL);
		}

		// Copie Substrate defines
		// SUBSTRATE_TODO: have SubstrateTranslatorData and both translator use the same define format to just add to the existing array one
		for (auto& Define : OutSubstrateDefines)
		{
			Module->AddIntegerEnvironmentDefine(*Define.Key, Define.Value);
		}
	}

	// Maps a material property to its source expression input, honoring preview expression overrides.
	bool GetExpressionInputDescription(EMaterialProperty Property, FMaterialInputDescription& Input)
	{
		if (PreviewInput.IsConnected() && Property == MP_EmissiveColor)
		{
			Input.Type = UE::Shader::EValueType::Float3;
			Input.Input = &PreviewInput;
			return true;
		}
		else
		{
			bool bResult = Params.MaterialInterface->GetMaterial()->GetExpressionInputDescription(Property, Input);
			/**
			* MP_SubsurfaceColor is currently hacked in the old translator to float4, 
			* but we rely on default types (i.e.float3) for default values in the material editor output.
			* 
			* This hack resolves the default value to use float4 rather than float3 until we can 
			* implement a permanent float4 alternative method in the new translator 
			* (i.e. work towards deprecating the MP_SubsurfaceColor hacks scattered throughout UE).
			*/
			if (Property == MP_SubsurfaceColor)
			{
				Input.Type = UE::Shader::EValueType::Float4;
				Input.ConstantValue = UE::Shader::FValue(Input.ConstantValue.AsLinearColor());
			}

			return bResult;
		}
	}
	
	// Semantic analysis pass over the live IR graph.
	//
	// Per entry point, walks back from the entry-point outputs through use edges at component-mask granularity:
	// mask-aware kinds (aggregate Composite, Subscript, Branch) drag in only the components their consumers
	// actually read, so dead lanes never reach the analyzer or the codegen.
	//
	// Entry points are processed in reverse execution order (vertex last) because some vertex-stage values
	// depend on what pixel/compute analysis decided (e.g. a CustomizedUV becomes dead in vertex if it's not
	// interpolated to any pixel-stage consumer).
	//
	// Per (instruction, entry point) it records:
	//   - LiveComponentMask  : the union of bits any consumer demanded.
	//   - NumUsers           : edge count the link step will tick down via NumProcessedUsers.
	//   - GraphProperties    : OR-merge of dependency-side graph properties (PixelStageOnly, ReadsPixelNormal, ...).
	//
	// It also runs the per-kind analyzer hooks: Analyze() once per value (across all entry points) and
	// AnalyzeInStage() once per (value, stage). Hooks are responsible for any sidecar state needed by later
	// phases: uniform parameter registration, preshader emission, virtual-texture stack setup, etc.
	//
	// Returns whether the module is still valid (no fatal errors were raised by the analysis).
	bool Step_AnalyzeIRGraph()
	{
		// Several vertex-stage values (interpolators, customized UVs) depend on the analysis results of pixel/compute
		// stages, so process stages in reverse execution order (vertex last).
		MIR::TTemporaryArray<int32> SortedEntryPointIndices { Module->GetNumEntryPoints() };
		for (int32 i = 0; i < Module->GetNumEntryPoints(); ++i)
		{
			SortedEntryPointIndices[i] = i;
		}
		SortedEntryPointIndices.StableSort([this](int32 A, int32 B)
		{
			return Module->GetEntryPoint(A).Stage > Module->GetEntryPoint(B).Stage;
		});

		TArray<TPair<MIR::FValue*, MIR::FComponentMask>> DependencyStack{};

		for (int32 EntryPointIndex : SortedEntryPointIndices)
		{
			MIR::FModule::FEntryPoint& EntryPoint = Module->GetEntryPoint(EntryPointIndex);

			FMemMark MemMark { FMemStack::Get() };
			DependencyStack.Reset();
			
			// Remove instructions from the given entry point outputs that, due to semantic analysis of previous other, are found not to contribute to the end result.
			// @massimo.tristano hoist this logic out of the analyzer into the translator driver or generalize the condition that decides which outputs are removed
			if (EntryPoint.Stage == MIR::Stage_Vertex)
			{
				EntryPoint.Outputs.RemoveAllSwap([this](const MIR::FInstruction* Instr)
				 {
					 const MIR::FSetMaterialOutput* SetMaterialOutput = MIR::As<MIR::FSetMaterialOutput>(Instr);
					 return SetMaterialOutput
						 && IsMaterialPropertyCustomizedUV(SetMaterialOutput->Property)
						 && (Module->GetStatistics().InterpolatedTexCoordsMask & (1 << (SetMaterialOutput->Property - MP_CustomizedUVs0))) == 0;
				 });
			}

			// Some final-stage outputs must be ordered (e.g. Normal before properties that may read it back); a stable
			// sort by output priority then name preserves authored order otherwise.
			Algo::StableSort(EntryPoint.Outputs, [](const MIR::FInstruction* A, const MIR::FInstruction* B)
			{
				int32 PriorityA = A->GetOutputPriority();
				int32 PriorityB = B->GetOutputPriority();
				return PriorityA != PriorityB ? PriorityA < PriorityB : A->GetName() < B->GetName();
			});

			// Push the entry point outputs as the roots from which to start the IR graph crawling.
			for (MIR::FInstruction* Output : EntryPoint.Outputs)
			{
				Output->AllocatePerEntryPointStorage(Module->GetNumEntryPoints(), Module->GetAllocator());
				DependencyStack.Push({ Output, MIR::AllComponentsMask });
			}

			// Crawl and analyze each live value in the IR graph by draining the dependency stack. When a value is considered
			// for analysis, first all its uses must have been processed. If not, they're pushed onto the dependency stack
			// and the cycle repets.
			while (!DependencyStack.IsEmpty())
			{
				AnalyzeTopDependency(DependencyStack, EntryPointIndex);
			}
		}

		return Module->IsValid();
	}

	// Single iteration of the analysis pass driven by Step_AnalyzeIRGraph: process the (value, requested-component-mask)
	// pair currently on top of DependencyStack and either defer it (if it has uncovered deps) or finalize it.
	//
	// Defer path: any use whose requested components aren't yet live in this entry point gets pushed onto the stack
	// with the missing component mask, and we leave the original entry on the stack to be re-processed later.
	// Per-entry-point storage is allocated lazily for those uses.
	//
	// Commit path (all deps resolved): pops the entry, then for the components newly added in this iteration:
	//   - propagates dependency graph properties into the consumer's Linkage[EntryPoint].GraphProperties.
	//   - bumps each dependency's Linkage[EntryPoint].NumUsers by one per emitted use edge.
	//   - runs Analyze() once per value and AnalyzeInStage() once per (value, stage).
	//   - folds the visited components into this value's live mask in this entry point.
	//
	// Per-iteration accounting: aggregate Composite (and other HasPerComponentUses kinds) re-contributes uses on
	// every iteration that adds new components, while fixed-arity kinds contribute exactly once on their first
	// iteration, so the sum across iterations equals one full walk over the consumer's final LiveComponentMask,
	// which is what the link step replays.
	void AnalyzeTopDependency(TArray<TPair<MIR::FValue*, MIR::FComponentMask>>& DependencyStack, int32 EntryPointIndex)
	{
		// Returns the components of Value that the analysis pass has already covered, accounting for non-instructions
		// that don't have per-entry-point linkage. Instructions report their accumulated LiveComponentMask; non-instructions are
		// atomic and use IsAnalyzed(Stage) as the marker (per-stage so a value reached from multiple entry points is
		// popped in each one).
		auto GetVisitedComponents = +[](const MIR::FValue* Value, int32 EntryPointIndex, MIR::EStage Stage) -> MIR::FComponentMask
		{
			return MIR::AsInstruction(Value)
				? Value->GetLiveComponents(EntryPointIndex)
				: Value->IsAnalyzed(Stage) ? MIR::AllComponentsMask : 0;
		};

		MIR::FModule::FEntryPoint& EntryPoint = Module->GetEntryPoint(EntryPointIndex);
		const MIR::EStage Stage = EntryPoint.Stage;
		const MIR::EValueFlags StageFlag = MIR::EValueFlags(1 << (int32)Stage);

		// Refer to the stack top value/component mask.
		MIR::FValue* TopValue = DependencyStack.Last().Key;
		MIR::FComponentMask TopMask = DependencyStack.Last().Value;
		check(!TopValue->IsPoison());

		// Retrieve the mask of components currently visited for current value in this stage.
		// Note: these were made live in previous iterations on this value.
		const MIR::FComponentMask AllComponentsVisited = GetVisitedComponents(TopValue, EntryPointIndex, Stage);

		// Compute the mask of components to analyze in this iteration.
		const MIR::FComponentMask NewComponentsToVisit = TopMask & ~AllComponentsVisited;

		// If mask is empty, components have already been processed due to this value having multiple users.
		if (NewComponentsToVisit == 0)
		{
			DependencyStack.Pop();
			return;
		}

		// For each use this value has in current stage, make sure the use components we're interested in
		// have been analyzed, otherwise push the dependency on the stack and bail out.
		TConstArrayView<MIR::FValue*> Uses = TopValue->GetUsesInStage(Stage);
		for (int32 UseIndex = 0; UseIndex < Uses.Num(); ++UseIndex)
		{
			// Some uses may be null. Ignore them.
			MIR::FValue* UseValue = Uses[UseIndex];
			if (!UseValue)
			{
				continue;
			}

			// Get the mask of the new components we need from this use, early out if no components are needed.
			const MIR::FComponentMask UseComponentsNeeded = TopValue->GetMaskReadFromUse(UseIndex, NewComponentsToVisit);
			if (UseComponentsNeeded == 0)
			{
				continue;
			}

			// Make sure the use, if it's an instruction, has a chance to allocate its per-entry-point linkage data.
			if (MIR::FInstruction* UseInstr = MIR::AsInstruction(UseValue))
			{
				UseInstr->AllocatePerEntryPointStorage(Module->GetNumEntryPoints(), Module->GetAllocator());
			}

			// Compute the components that we need from this use but haven't been analyzed yet.
			const MIR::FComponentMask UseComponentsNeededAndMissing = UseComponentsNeeded & ~GetVisitedComponents(UseValue, EntryPointIndex, Stage);
			if (UseComponentsNeededAndMissing != 0)
			{
				// Some component needs analysis. Push the dependency.
				DependencyStack.Push({ UseValue, UseComponentsNeededAndMissing });
			}
		}

		// If some new dependency were pushed, defer this entry until they all return.
		if (DependencyStack.Last().Key != TopValue)
		{
			return;
		}

		// All dependencies are resolved; we're ready to process the requested components for this value.
		DependencyStack.Pop();

		MIR::FInstruction* TopInstr = MIR::AsInstruction(TopValue);

		// In some cases (e.g. Aggregate composites) the set of uses the value has depends on its component mask, which
		// in turn depends on its uses. This is so that we can accurately identify what components of the composites are
		// truly needed and dead code the rest. For example, an aggregate branch will tell its true/false values to not
		// compile the attributes that aren't really requested downstream. This is done for performance, but more importantly
		// to accurately propagate the graph properties through the graph and avoid cases where the translator rejects
		// a graph that would have otherwise been valid with more granular analysis.
		if (AllComponentsVisited == 0 || TopValue->HasPerComponentUses())
		{
			// Propagate the graph properties from the use components we haven't seen yet and
			// increment each use users counter (necessary for accurate instruction linking).
			MIR::EGraphProperties Properties = MIR::EGraphProperties::None;
			for (int32 UseIndex = 0; UseIndex < Uses.Num(); ++UseIndex)
			{
				// Some uses may be null. Ignore them.
				MIR::FValue* UseValue = Uses[UseIndex];
				if (!UseValue)
				{
					continue;
				}

				// Get the mask of the new components we need from this use, early out if no components are needed.
				const MIR::FComponentMask UseComponentsNeeded = TopValue->GetMaskReadFromUse(UseIndex, NewComponentsToVisit);
				if (UseComponentsNeeded == 0)
				{
					continue;
				}

				// Propagate the graph properties from the use.
				Properties |= UseValue->GetGraphProperties(EntryPointIndex);

				// Update the number of users the use has, if it's an instruction.
				if (MIR::FInstruction* UseInstr = MIR::AsInstruction(UseValue))
				{
					UseInstr->Linkage[EntryPointIndex].NumUsers += 1;
				}
			}
			if (TopInstr)
			{
				TopInstr->Linkage[EntryPointIndex].GraphProperties |= Properties;
			}
		}

		// Some instructions (e.g. SetMaterialOutput) need to have this information.
		ValueAnalyzer.CurrentEntryPointIndex = EntryPointIndex;

		// If value hasn't been analyzed in any stage yet, do so.
		if ((TopValue->Flags & MIR::EValueFlags::AnalyzedInAllStagesMask) == MIR::EValueFlags::None)
		{
			ValueAnalyzer.Analyze(TopValue);
		}

		// If value hasn't been analyzed in this stage yet, do so.
		if (!TopValue->HasFlags(StageFlag))
		{
			ValueAnalyzer.AnalyzeInStage(TopValue, Stage);
		}

		// Mark the value as being analyzed in this stage.
		TopValue->SetFlags(StageFlag);

		// New components visited. Update the live component mask on this value (if an instruction).
		if (TopInstr)
		{
			TopInstr->Linkage[EntryPointIndex].LiveComponentMask |= NewComponentsToVisit;
		}
	}

	// Post-analysis fixups that require the full IR graph to be finalized (buffer layout, preshader codegen).
	bool Step_PerformModuleWideAnalysis()
	{
		// Pass-2 backward precision propagation, gated by r.Material.Translator.PrecisionBackwardProp.
		// Runs before PreshaderFixup so any Analysis_Half changes are visible to the half/full preshader
		// buffer split. The pass is currently a no-op on preshader values themselves (backward propagation
		// doesn't run on uniforms), but this might change in the future.
		ValueAnalyzer.PerformBackwardPrecisionPropagation();

		// Initialize precision flag on values that were never analyzed, such as folded operations that never ended
		// up in the output graph.  Needed before FinalizeConnectionInsightPrecision.
		for (auto OutputValueIt = OutputValues.CreateIterator(); OutputValueIt; ++OutputValueIt)
		{
			if (!(OutputValueIt.Value()->Flags & MIR::EValueFlags::AnalyzedInAllStagesMask))
			{
				MIR::ResolveAnalysisPrecision(OutputValueIt.Value(), ValueAnalyzer.bDefaultParametersHalf);
			}
		}

		// With precision analysis done, update bIsHalf from each producing value's Analysis_Half flag,
		// so the graph editor can color half-precision wires.
		MetadataBuilder.FinalizeConnectionInsightPrecision();

		// After the entire tree has been analyzed, we can run fixup, which allocates output buffer offsets and fixes up
		// parameter evaluations and preshader bytecode with those.
		UE::Shader::FPreshaderData& PreshaderData = Module->GetCompilationOutput().UniformExpressionSet.GetPreshaderData();
		Preshader.PreshaderFixup(PreshaderData, Module, ValueAnalyzer.Insights);

		// If the material doesn't use expression shading models, or they aren't valid, initialize the shading models to the ones from the material.
		if (!Params.MaterialInterface->IsShadingModelFromMaterialExpression() || !Module->ShadingModelsFromCompilation.IsValid())
		{
			Module->ShadingModelsFromCompilation = Params.MaterialInterface->GetShadingModels();
			UMaterialInterface::FilterOutPlatformShadingModels(Module->GetShaderPlatform(), Module->ShadingModelsFromCompilation);
		}

		// Check the number of post process input is not too large
		int32 NumPostProcessInputs = Module->CompilationOutput.GetNumPostProcessInputsUsed();
		if (NumPostProcessInputs > kPostProcessMaterialInputCountMax)
		{
			Module->AddError(nullptr, FString::Printf(TEXT("Maximum Scene Texture post process inputs exceeded (%d > %d), between SceneTexture nodes with PostProcessInputs or UserSceneTexture nodes."), NumPostProcessInputs, kPostProcessMaterialInputCountMax));
		}

		// Generate specific code and define.
		GenerateSubstrateMaterialCompilationOutputAndDefines();

		// Validate environment defines
		ValidateEnvironmentDefines();

		// If the layers expression resolved an instance override during Build, feed it back to the material
		// resource so the editor topology widget can display the instanced layer stack.
		if (FMaterialLayersFunctions* InstancedLayers = UserData.Get<FMaterialLayersFunctions>())
		{
			if (FMaterialResource* Resource = Params.MaterialInterface->GetMaterialResource(Module->ShaderPlatform))
			{
				Resource->FeedbackMaterialLayersInstancedGraphFromCompilation(InstancedLayers);
			}
		}

		// Complete the setup of the MaterialCompilationOutput instance
		FinishSetupMaterialCompilationOutput();

		return Module->IsValid();
	}

	// Catches environment defines that conflict with the material's blend mode or feature set.
	void ValidateEnvironmentDefines()
	{
		// Match various defines against the material configuration
		if (Module->EnvironmentDefines.Contains(TEXT("MIR.SceneDepth")))
		{
			Module->SetUsesSceneDepth();

			// @todo-jason.hoerner - Support for material instance blend mode overrides needed.
			if (Params.MaterialInterface->GetMaterial()->MaterialDomain != MD_PostProcess && !IsTranslucentBlendMode(Params.MaterialInterface->GetMaterial()->BlendMode))
			{
				Module->AddError(nullptr, TEXT("Only transparent or postprocess materials can read from scene depth."));
			}
		}

		// Remove all environment defines that have the "MIR." prefix as they are not meant to propagate into the set of compiler environment defines.
		TCHAR DefineMIRPrefix[5] = {};
		for (auto Iter = Module->EnvironmentDefines.CreateIterator(); Iter; ++Iter)
		{
			Iter->ToStringTruncate(DefineMIRPrefix, UE_ARRAY_COUNT(DefineMIRPrefix));
			if (FCString::Strncmp(DefineMIRPrefix, TEXT("MIR."), UE_ARRAY_COUNT(DefineMIRPrefix)) == 0)
			{
				Iter.RemoveCurrent();
			}
		}
	}
	
	// Fills in the compilation output that downstream systems (shader compiler, renderer) depend on.
	void FinishSetupMaterialCompilationOutput()
	{
		FMaterialCompilationOutput& CompilationOutput = Module->CompilationOutput;

		// UniformExpressionSet
		CompilationOutput.UniformExpressionSet.SetParameterCollections(Module->ParameterCollections);

		// Create CompactUniformsVS so the MaterialVS uniform buffer struct gets declared in the shader.
		// VS-frequency preshader outputs were allocated first in PreshaderFixup, so the compact VS buffer
		// can reference the contiguous prefix of the PreshaderBuffer.
		if (UseMaterialVSUniformBuffer())
		{
			FCompactUniformExpressionSet* CompactUniformsVS = CompilationOutput.UniformExpressionSet.CreateCompactUniformsVS();
			check(CompactUniformsVS);
			CompactUniformsVS->UniformPreshaderBufferSize = Preshader.VSPreshaderFloat4s;
		}
		else
		{
			CompilationOutput.UniformExpressionSet.EmptyCompactUniformsVS();
		}

		// NumUsedUVScalars
		CompilationOutput.NumUsedUVScalars = Module->Statistics.NumInterpolatedTexCoords * 2;

		// Combined TexCoord array budget. CustomizedUVs/native interpolated TexCoords plus user vertex
		// interpolators (packed two scalars per float2 entry) must fit in 16 float2 TexCoord entries.
		// Mirrors the MaxNumScalars check in FHLSLMaterialTranslator::TranslateMaterial.
		{
			const int32 NumUserInterpEntries = FMath::DivideAndRoundUp(Module->Statistics.NumUsedVertexInterpolatorFloatRegisters, 2);
			const int32 TotalEntries = Module->Statistics.NumInterpolatedTexCoords + NumUserInterpEntries;
			const int32 MaxEntries = 8 * 2;
			if (TotalEntries > MaxEntries)
			{
				Module->AddError(nullptr, FString::Printf(TEXT("Maximum number of vertex interpolators exceeded. (%d / %d float2 entries) (TexCoord: %d scalars, Custom: %d scalars)"),
					TotalEntries, MaxEntries,
					Module->Statistics.NumInterpolatedTexCoords * 2,
					Module->Statistics.NumUsedVertexInterpolatorFloatRegisters));
			}
		}

		// NumVirtualTextureFeedbackRequests / EstimatedNumVirtualTextureLookups
		int32 NumVirtualTextureFeedbackRequests = 0;
		for (const FValueAnalyzer::FVTStackEntry& VTStack : ValueAnalyzer.VTStacks)
		{
			NumVirtualTextureFeedbackRequests += VTStack.bGenerateFeedback ? 1 : 0;
		}
		CompilationOutput.NumVirtualTextureFeedbackRequests = NumVirtualTextureFeedbackRequests;
		CompilationOutput.EstimatedNumVirtualTextureLookups = ValueAnalyzer.VTStacks.Num();

		// Simple on/off flags depending on whether a non-default value is set to some material property
		CompilationOutput.bUsesWorldPositionOffset  = MaterialPropertyHasNonZeroValue(MP_WorldPositionOffset);
		CompilationOutput.bUsesPixelDepthOffset     = MaterialPropertyHasNonZeroValue(MP_PixelDepthOffset);
		CompilationOutput.bUsesAnisotropy           = MaterialPropertyHasNonZeroValue(MP_Anisotropy);
		CompilationOutput.bUsesOpacityMask          = Module->IsMaterialPropertyUsed(MP_OpacityMask);
		CompilationOutput.bUsesOpacity              = Module->IsMaterialPropertyUsed(MP_Opacity);

		SubstrateTranslatorData.EnableAnisotropy(CompilationOutput.bUsesAnisotropy);

		// Check if displacement is actually used (disable if it was left at the default, out-of-range negative sentinel)
		const MIR::FValue* DisplacementValue = Module->GetPropertyValue(MP_Displacement);
		const MIR::FConstant* DisplacementConstant = DisplacementValue ? DisplacementValue->As<MIR::FConstant>() : nullptr;
		const bool bDisplacementConnected = DisplacementValue && ((DisplacementConstant == nullptr) || (DisplacementConstant->Get<MIR::TFloat>() >= 0.0f));
		CompilationOutput.bUsesDisplacement 	 |= DoesPlatformSupportNanite(Module->GetShaderPlatform()) && Params.MaterialInterface->IsTessellationEnabled() && bDisplacementConnected;
		CompilationOutput.bModifiesMeshPosition  |= CompilationOutput.bUsesPixelDepthOffset || CompilationOutput.bUsesWorldPositionOffset || CompilationOutput.bUsesDisplacement;

		// A material is atlas-compatible if it doesn't sample vertex position, scene depth, scene textures, or manipulate UVs, OR if the artist forced compatibility.
		UMaterial const* const BaseMaterial = Params.MaterialInterface->GetMaterial();
		const bool bForceAtlasCompatible = BaseMaterial && BaseMaterial->bForceCompatibleWithLightFunctionAtlas;
		CompilationOutput.bIsLightFunctionAtlasCompatible = (!Module->UsesVertexPosition() && !Module->UsesSceneDepth() && !CompilationOutput.bNeedsSceneTextures && !Module->PotentiallyManipulateTexCoords()) || bForceAtlasCompatible;

		// Run a final material compilation output validation and report any error reported.
		TArray<FString> ValidationErrors;
		UE::MaterialTranslatorUtils::FinalCompileValidation(
			Emitter.BaseMaterial,
			CompilationOutput,
			Module->GetCompiledShadingModels(),
			Module->GetBlendMode(),
			Module->IsMaterialPropertyUsed(MP_FrontMaterial),
			Module->GetShaderPlatform(),
			ValidationErrors);

		for (const FString& ValidationError : ValidationErrors)
		{
			Module->AddError(nullptr, *ValidationError);
		}
	}

	// Linearizes the IR graph into ordered instruction lists, one per entry point.
	void Step_LinkInstructions()
	{
		TArray<MIR::FInstruction*> InstructionStack{};

		for (int32 EntryPointIndex = 0; EntryPointIndex < Module->GetNumEntryPoints(); ++EntryPointIndex)
		{
			FMemMark MemMark { FMemStack::Get() };

			// This function walks the instruction graph and puts each instruction into the inner most possible block.
			InstructionStack.Reset();

			MIR::FModule::FEntryPoint& EntryPoint = Module->GetEntryPoint(EntryPointIndex);

			// Push all entry point final outputs onto the instruction stack to begin.
			// Note: the first output on the stack will be the first to be evaluated in the entry point root block.
			for (MIR::FValue* Output : EntryPoint.Outputs)
			{
				if (Output->Kind != MIR::EValueKind::VK_Nop)
				{
					if (MIR::FInstruction* Instr = MIR::AsInstruction(Output))
					{
						Instr->Linkage[EntryPointIndex].Block = &EntryPoint.RootBlock;
						InstructionStack.Push(Instr);
					}
				}
			}

			while (!InstructionStack.IsEmpty())
			{
				MIR::FInstruction* Instr = InstructionStack.Pop();
				MIR::FBlock* InstrBlock = Instr->Linkage[EntryPointIndex].Block;

				// Push the instruction to its block in reverse order (push front)
				Instr->Linkage[EntryPointIndex].Next = InstrBlock->Instructions;
				InstrBlock->Instructions = Instr;

				// NOP instructions uses are only analyzed but not evaluated. Ignore them.
				if (Instr->As<MIR::FNop>())
				{
					continue;
				}

				// Walk the actual uses for this instruction's live components. The analyzer bumped NumUsers across
				// iterations using the same component-mask filter, so the totals match and NumProcessedUsers reaches
				// NumUsers exactly when the dep is fully consumed.
				const MIR::FComponentMask LiveMask = Instr->Linkage[EntryPointIndex].LiveComponentMask;
				TConstArrayView<MIR::FValue*> Uses = Instr->GetUsesInStage(EntryPoint.Stage);
				for (int32 UseIndex = 0; UseIndex < Uses.Num(); ++UseIndex)
				{
					MIR::FInstruction* UseInstr = MIR::AsInstruction(Uses[UseIndex]);
					if (!UseInstr || Instr->GetMaskReadFromUse(UseIndex, LiveMask) == 0)
					{
						continue;
					}

					MIR::FBlock* TargetBlock = Instr->GetTargetBlockForUse(EntryPointIndex, UseIndex);

					// Update dependency's block to be a child of current instruction's block.
					if (TargetBlock != InstrBlock)
					{
						TargetBlock->Parent = InstrBlock;
						TargetBlock->Level = InstrBlock->Level + 1;
					}

					// Set the dependency's block to the common block between its current block and this one.
					MIR::FInstructionLinkage& UseLinkage = UseInstr->Linkage[EntryPointIndex];

					UseLinkage.Block = UseLinkage.Block
						? UseLinkage.Block->FindCommonParentWith(TargetBlock)
						: TargetBlock;

					// Increase the number of times this dependency instruction has been considered.
					++UseLinkage.NumProcessedUsers;
					check(UseLinkage.NumProcessedUsers <= UseLinkage.NumUsers);

					// If all dependants have been processed, we can carry the processing from this dependency.
					if (UseLinkage.NumProcessedUsers == UseLinkage.NumUsers)
					{
						InstructionStack.Push(UseInstr);
					}
				}
			}
		}
	}

	// Last step, produces debug/editor artifacts from the completed module.
	void Step_FinalizeArtifacts()
	{
		// Finalize the material insights debug information
		GenerateDebugInsights();
	}

	// Produces the debug insight payload consumed by the material editor for diagnostics display.
	void GenerateDebugInsights()
	{
		if (!Params.TargetInsights)
		{
			return;
		}

		// Dump the module IR to string and store it inside the material insights.
		Params.TargetInsights->IRString = MIR::DebugDumpIR(Params.MaterialInterface->GetFullName(), *Module, Params.TargetInsights);
		
		// Dump the requested debugging information
		if (CVarMaterialIRDebugDumpLevel.GetValueOnGameThread() >= 1)
		{
			FString FilePath = FPaths::Combine(FPaths::ProjectSavedDir(), "Materials", TEXT("IRDump.txt"));
			FFileHelper::SaveStringToFile(Params.TargetInsights->IRString, *FilePath);
		}
	}
	
	/* Auxiliary functions */

	// This function returns whether a given property is active in the translating material.
	// Some properties may be deactivated in the material, such as CustomizedUVx properties, or properties that are inactive for the material's blend mode.
	bool PropertyIsActiveInMaterial(const EMaterialProperty Property)
	{
		if (!Emitter.MaterialInterface->IsPropertyActive(Property))
		{
			return false;
		}
		if (IsMaterialPropertyCustomizedUV(Property) && Property >= MP_CustomizedUVs0 + Emitter.BaseMaterial->NumCustomizedUVs)
		{
			return false;
		}
		return true;
	}

	// Records a single connection insight for an expression input that has a built value flowing into it.
	// Resolves through subgraph output mappings, mirroring the producer side of RequestInputValue.
	void PushInputConnectionInsight(const UObject* InputObject, const FExpressionInput* Input, int32 InputIndex)
	{
		const int32 OutputIndex = Input->GetConnectedOutputIndex();
		if (OutputIndex == INDEX_NONE || !Input->Expression)
		{
			return;
		}
		FExpressionOutput* Output = Input->Expression->GetOutput(OutputIndex);

		// Resolve through subgraph output mappings if the connected expression declares a subgraph.
		FSubgraphContext* Context = CurrentContext;
		FSubgraphContext* SubgraphCtx;
		if (MIR::Find(SubgraphContexts, { Input->Expression, Context }, SubgraphCtx)
			&& OutputIndex < SubgraphCtx->NumOutputs
			&& SubgraphCtx->Outputs[OutputIndex].Expression)
		{
			const MIR::FSubgraphOutputMapping& Mapping = SubgraphCtx->Outputs[OutputIndex];
			Output = Mapping.Expression->GetOutput(Mapping.OutputIndex);
			Context = SubgraphCtx;
		}

		MIR::FValue** ValuePtr = OutputValues.Find({ Output, Context });
		if (ValuePtr)
		{
			MetadataBuilder.OnConnection(InputObject, InputIndex, Input->Expression, OutputIndex, *ValuePtr);
		}
	}

	// Adds an expression connection insight to the MaterialInsights instance, if any.
	void PushExpressionConnectionInsights(UMaterialExpression* Expression)
	{
		if (!Params.TargetInsights || CurrentContext != RootContext)
		{
			return;
		}

		// Subgraph expressions (e.g. function calls) get their input pin insights from
		// RequestSubgraphInputValue, ignore them here as they haven't been built yet.
		bool bIsExpressionSubgraph = SubgraphContexts.Contains({ Expression, CurrentContext });
		if (bIsExpressionSubgraph)
		{
			return;
		}

		// Go over all expression inputs and emit the connection insights for those that have a value coming in.
		for (FExpressionInputIterator It{ Expression }; It; ++It)
		{
			PushInputConnectionInsight(Expression, It.Input, It.Index);
		}

		// Named Reroute Usages can reference a Declaration node without a direct input wire, so we need to treat those as
		// virtual inputs, and record insights for the parent Declaration.  Without this, pins/wires feeding into a
		// Declaration don't have any color.  Deduped so a declaration referenced by several usages records the edge once.
		if (UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Expression))
		{
			UMaterialExpressionNamedRerouteDeclaration* Declaration = Usage->Declaration;
			if (Declaration && !RerouteDeclarationInsightsRecorded.Contains(Declaration))
			{
				RerouteDeclarationInsightsRecorded.Add(Declaration);
				PushInputConnectionInsight(Declaration, &Declaration->Input, /*InputIndex*/ 0);
			}
		}
	}

	// Returns whether a material property (e.g. MP_BaseColor) has a value assigned that isn't a constant zero.
	// Used to determine if a property is being used.
	bool MaterialPropertyHasNonZeroValue(EMaterialProperty InProperty)
	{
		return Module->GetPropertyValue(InProperty) && !Module->GetPropertyValue(InProperty)->AreAllExactlyZero();
	}
};

namespace Internal {

	TOptional<FValue*> RequestInputValue(FModuleBuilderImpl* Builder, const FExpressionInput* Input)
	{
		return Builder->RequestInputValue(Input);
	}
	
	void BindValueToExpressionOutput(FModuleBuilderImpl* Builder, const FExpressionOutput* Output, FValue* Value)
	{
		Builder->OutputValues.Add({Output, Builder->CurrentContext}, Value);
	}

	void BindPreMaskValueToExpressionOutput(FModuleBuilderImpl* Builder, const FExpressionOutput* Output, FValue* Value)
	{
		Builder->PreMaskOutputValues.Add({Output, Builder->CurrentContext}, Value);
	}

	void DeclareSubgraph(FModuleBuilderImpl* Builder, FName Name, int32 NumInputs, TConstArrayView<FSubgraphOutputMapping> Outputs)
	{
		Builder->DeclareSubgraph(Name, NumInputs, Outputs);
	}

	void DeclareSubgraph(FModuleBuilderImpl* Builder, FName Name, int32 NumInputs, TConstArrayView<FSubgraphOutputMapping> Outputs, FMaterialParameterInfo const& ParameterOwner)
	{
		Builder->DeclareSubgraph(Name, NumInputs, Outputs, ParameterOwner);
	}

	FMaterialParameterInfo GetCurrentParameterOwner(FModuleBuilderImpl* Builder)
	{
		return Builder->GetCurrentParameterOwner();
	}

	TOptional<FValue*> RequestSubgraphInputValue(FModuleBuilderImpl* Builder, int32 InputIndex)
	{
		return Builder->RequestSubgraphInputValue(InputIndex);
	}

	UMaterialExpression* GetSubgraphExpression(FModuleBuilderImpl* Builder)
	{
		return Builder->CurrentContext->SubgraphExpression;
	}

	const FSubgraphContext* GetCurrentSubgraph(const FModuleBuilderImpl* Builder)
	{
		return Builder->CurrentContext;
	}

	void ApplySubgraphParameterOverride(FModuleBuilderImpl* Builder, FName ParameterName, FMaterialParameterMetadata& InOutMeta)
	{
		// Collect the subgraph expressions along the active chain.
		// Then iterate in reverse so outer scopes win on first hit.
		TArray<UMaterialExpression*, TInlineAllocator<8>> Chain;
		for (FSubgraphContext const* Ctx = Builder->CurrentContext; Ctx; Ctx = Ctx->Parent)
		{
			if (Ctx->SubgraphExpression)
			{
				Chain.Add(Ctx->SubgraphExpression);
			}
		}
		FMaterialParameterMetadata OverrideMeta;
		for (int32 Index = Chain.Num() - 1; Index >= 0; --Index)
		{
			if (UMaterialExpressionMaterialFunctionCall* Call = Cast<UMaterialExpressionMaterialFunctionCall>(Chain[Index]))
			{
				if (Call->MaterialFunction && Call->MaterialFunction->GetParameterOverrideValue(InOutMeta.Value.Type, ParameterName, OverrideMeta))
				{
					InOutMeta.Value = OverrideMeta.Value;
					return;
				}
			}
		}
	}

} // namespace Internal

FModuleBuilder::FModuleBuilder(const MIR::FModuleBuildParams& Params)
{
	Impl = MIR::MemStackAlloc<MIR::Internal::FModuleBuilderImpl>(Allocator, Allocator);
	Impl->Params = Params;
}

FModuleBuilder::~FModuleBuilder()
{
	Impl->~FModuleBuilderImpl();
}
	
FUserData& FModuleBuilder::UserData()
{
	return Impl->UserData;
}

bool FModuleBuilder::Build(MIR::FModule* TargetModule)
{
	FMemMark MemMark { FMemStack::Get() };

	// Initialize the module to a blank slate, initialize the builder auxiliary data
	// and the emitter for IR values emission.
	Impl->Step_Initialize(TargetModule);
	
	// Main step. It crawls the expression graph and calls the Build() function on each
	// visited expression in order to emit the IR values that implement that expression
	// semantics. At the end of this step the IR values graph has been built, but is still
	// missing the root SetMaterialProperty instructions.
	if (!Impl->Step_BuildMaterialExpressionsToIRGraph())
	{
		return false;
	}

	// New that we have generated the IR for the front material output, we store it on a custom output used explicitely later in materials.
	// We also generate the IR for the fully simplified version of the front material output (reprocess all the substrate nodes with the FullySimplified context).
	// Then a material shader can decide to use the normal of fully simplified materials based on SUBSTRATE_USE_FULLYSIMPLIFIED_MATERIAL from this single translated shader file.
	if (!Impl->Step_BuildSubstrateFrontMaterialOutput())
	{
		return false;
	}

	// Materials dont have a final "output expression", so this step grabs the values flowing
	// into the material property output pins (if any) and generates SetMaterialProperty instructions
    // handling details such as default values, preview material expression, etc.
	if (!Impl->Step_EmitSetMaterialPropertyInstructions())
	{
		return false;
	}

	// Once Step_EmitSetMaterialPropertyInstructions has succeeded the IR graph is complete enough
	// to visualize. Dump it on scope exit so we always get the visualization regardless of whether
	// later steps succeed or fail.
	ON_SCOPE_EXIT
	{
		if (CVarMaterialIREnableDumpIRGraph.GetValueOnAnyThread())
		{
			MIR::DebugDumpIRUseGraph(Impl->Params.MaterialInterface->GetFullName(), *TargetModule);
		}
	};

	// Now that the full IR graph has been produced, starting from the output instructions of each
	// entry point, crawl the IR graph backwards in order to let each value analyze itself. A value
	// is analyzed only after all its dependencies (its uses) have been analyzed first, so that when
	// a value is analyzed it is guaranteed to have all the information to properly analyze itself.
	// In this step is performed semantic analysis, where a value can potentially throw new errors depending
	// on the semantic context it is placed in (for instance, an instruction can be executed only in
	// specific stages will throw an error if it finds itself being executed in an incorrect stage.
	if (!Impl->Step_AnalyzeIRGraph())
	{
		return false;
	}
	
	// Once the module individual IR values have been fully analyzed succesfully, we can do module-wide
	// analysis and validation, for instance checking that max limits haven't exceeded, or that an
	// incompatible set of material features are turned on all at once.
	if (!Impl->Step_PerformModuleWideAnalysis())
	{
		return false;
	}
	
	// The IR graph has now been been fully produced and is valid. Proceed to link instructions together,
	// placing each instruction into its own parent block. This is done in a way to put instructions in the
	// narrowest possible scope that still puts them in an execution order that will occur after its dependencies
	// have occurred.
	Impl->Step_LinkInstructions();
	
	// Populate all other non IR-graph artifacts such as the CompilationOutput and the EnvironmentDefines
	// data structures.
	Impl->Step_FinalizeArtifacts();

	return true;
}

} // namespace MIR

#endif // #if WITH_EDITOR
