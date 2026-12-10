// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMaterialValidationSwitchDetailPanel.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserMenuContexts.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionStaticBoolParameter.h"
#include "Materials/MaterialExpressionStaticSwitch.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"

#include "Materials/MaterialFunctionInterface.h"
#include "MaterialExpressionIO.h"
#include "Materials/MaterialExpression.h"
#include "DiffTool/Widgets/SMaterialDiff.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "MaterialEditor/PreviewMaterial.h"
#include "MaterialGraph/MaterialGraph.h"
#include "MaterialGraph/MaterialGraphSchema.h"
#include "MaterialStatsCommon.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialLayersFunctions.h"
#include "MaterialValidationAssetData.h"
#include "MaterialValidationGroup.h"
#include "MaterialValidationLibrary.h"
#include "MaterialValidationModule.h"
#include "Misc/ScopedSlowTask.h"
#include "ToolMenus.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Framework/Application/SlateApplication.h"
#include "MaterialEditingLibrary.h"
#include "MaterialValidationLibraryTypes.h"
#include "Materials/MaterialExpression.h"

#define LOCTEXT_NAMESPACE "MaterialValidationSwitchDetailPanel"

void SSwitchDetailPanel::CompileBranchStats(
	TSharedPtr<FPermutationSwitchEntry>& Entry,
	UMaterial* SourceMaterial,
	UMaterialExpression* TrueBranchExpr, int32 TrueOutputIndex,
	UMaterialExpression* FalseBranchExpr, int32 FalseOutputIndex)
{
	if (!SourceMaterial || !Entry.IsValid())
	{
		return;
	}

	// Helper lambda: create a temp material, connect an expression to its emissive output, compile, extract stats
	auto CompileBranch = [SourceMaterial](UMaterialExpression* BranchExpr, int32 OutputIndex, int32& OutInstructions, int32& OutTexSamples)
	{
		OutInstructions = -1;
		OutTexSamples = -1;

		if (!BranchExpr)
		{
			OutInstructions = 0;
			OutTexSamples = 0;
			return;
		}

		// Create a transient preview material
		UPreviewMaterial* TempMaterial = NewObject<UPreviewMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		TempMaterial->bIsPreviewMaterial = true;
		TempMaterial->bEnableNewHLSLGenerator = SourceMaterial->bEnableNewHLSLGenerator;
		TempMaterial->bEnableNewHLSLGeneratorOverridden = SourceMaterial->bEnableNewHLSLGeneratorOverridden;
		TempMaterial->MaterialTranslatorProfile = SourceMaterial->MaterialTranslatorProfile;
		TempMaterial->SetShadingModel(MSM_Unlit); // Minimize baseline shader overhead

		// Share the source material's expression collection so all expressions are available
		TempMaterial->AssignExpressionCollection(SourceMaterial->GetExpressionCollection());

		// Directly connect the branch expression to the emissive input
		// Avoid ConnectToPreviewMaterial which has Substrate side effects that can
		// create additional nodes and modify shared expression state.
		FExpressionInput * EmissiveInput = TempMaterial->GetExpressionInputForProperty(MP_EmissiveColor);
		if (EmissiveInput)
		{
			EmissiveInput->Expression = BranchExpr;
			EmissiveInput->OutputIndex = OutputIndex;
		}

		// Update cached expression data before compilation
		TempMaterial->UpdateCachedExpressionData();

		// Trigger compilation
		TempMaterial->PreEditChange(nullptr);
		TempMaterial->PostEditChange();

		// Extract stats from the compiled material resource
		FMaterialResource* Resource = TempMaterial->GetMaterialResource(GMaxRHIShaderPlatform);
		if (Resource)
		{
			if (!Resource->IsGameThreadShaderMapComplete())
			{
				Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::High);
			}
			Resource->FinishCompilation();


			FMaterialStatistics Stats = UMaterialEditingLibrary::GetStatistics(TempMaterial);
			OutInstructions = Stats.NumPixelShaderInstructions;
			OutTexSamples = Stats.NumPixelTextureSamples;
		}

		if (EmissiveInput)
		{
			EmissiveInput->Expression = nullptr;
			EmissiveInput->OutputIndex = 0;
		}

		// Clean up — disconnect expressions so we don't corrupt the source material's graph
		TempMaterial->AssignExpressionCollection(FMaterialExpressionCollection());

		// Mark for GC
		TempMaterial->MarkAsGarbage();
	};

	// Compile both branches
	CompileBranch(TrueBranchExpr, TrueOutputIndex, Entry->TrueBranchInstructions, Entry->TrueBranchCompiledTexSamples);
	CompileBranch(FalseBranchExpr, FalseOutputIndex, Entry->FalseBranchInstructions, Entry->FalseBranchCompiledTexSamples);
}



/** Collect all expressions reachable from an input, walking backwards through the graph. */
static void CollectReachableExpressions(const FExpressionInput& Input, TSet<UMaterialExpression*>& OutReachable)
{
	if (!Input.Expression || OutReachable.Contains(Input.Expression))
	{
		return;
	}

	OutReachable.Add(Input.Expression);

	// Follow all inputs recursively
	for (FExpressionInputIterator It(Input.Expression); It; ++It)
	{
		if (It.Input && It.Input->Expression)
		{
			CollectReachableExpressions(*It.Input, OutReachable);
		}
	}
}

void SSwitchDetailPanel::OpenBranchDiffWindow(
	TSharedPtr<FPermutationSwitchEntry> Entry,
	UMaterial* SourceMaterial,
	UMaterialExpression* TrueBranchExpr, int32 TrueOutputIndex,
	UMaterialExpression* FalseBranchExpr, int32 FalseOutputIndex)
{
	if (!SourceMaterial || !Entry.IsValid())
	{
		return;
	}

	auto CreateBranchMaterial = [SourceMaterial](UMaterialExpression* BranchExpr, int32 OutputIndex, const FString& Suffix) -> UPreviewMaterial*
	{
		UPreviewMaterial* BranchMat = NewObject<UPreviewMaterial>(GetTransientPackage(), *FString::Printf(TEXT("BranchPreview_%s"), *Suffix), RF_Transient);
		BranchMat->bIsPreviewMaterial = true;
		BranchMat->bEnableNewHLSLGenerator = SourceMaterial->bEnableNewHLSLGenerator;
		BranchMat->bEnableNewHLSLGeneratorOverridden = SourceMaterial->bEnableNewHLSLGeneratorOverridden;
		BranchMat->MaterialTranslatorProfile = SourceMaterial->MaterialTranslatorProfile;

		if (BranchExpr)
		{
			// Collect only the expressions reachable from this branch
			TSet<UMaterialExpression*> ReachableExprs;
			FExpressionInput BranchInput;
			BranchInput.Expression = BranchExpr;
			BranchInput.OutputIndex = OutputIndex;
			CollectReachableExpressions(BranchInput, ReachableExprs);

			// Build a filtered expression collection with only reachable expressions
			FMaterialExpressionCollection FilteredCollection;
			for (UMaterialExpression* Expr : SourceMaterial->GetExpressions())
			{
				if (ReachableExprs.Contains(Expr))
				{
					FilteredCollection.Expressions.Add(Expr);
				}
			}
			BranchMat->AssignExpressionCollection(FilteredCollection);
			BranchExpr->ConnectToPreviewMaterial(BranchMat, OutputIndex);
		}
		else
		{
			// Empty branch — assign empty collection
			BranchMat->AssignExpressionCollection(FMaterialExpressionCollection());
		}

		return BranchMat;
	};

	UPreviewMaterial* TrueMat = CreateBranchMaterial(TrueBranchExpr, TrueOutputIndex, TEXT("True"));
	UPreviewMaterial* FalseMat = CreateBranchMaterial(FalseBranchExpr, FalseOutputIndex, TEXT("False"));

	// Create material graphs for the diff
	UMaterialGraph* TrueGraph = CastChecked<UMaterialGraph>(
		FBlueprintEditorUtils::CreateNewGraph(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UMaterialGraph::StaticClass()),
			UMaterialGraph::StaticClass(), UMaterialGraphSchema::StaticClass()));
	TrueGraph->Material = TrueMat;
	TrueGraph->MaterialFunction = nullptr;
	TrueGraph->RebuildGraph();

	UMaterialGraph* FalseGraph = CastChecked<UMaterialGraph>(
		FBlueprintEditorUtils::CreateNewGraph(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UMaterialGraph::StaticClass()),
			UMaterialGraph::StaticClass(), UMaterialGraphSchema::StaticClass()));
	FalseGraph->Material = FalseMat;
	FalseGraph->MaterialFunction = nullptr;
	FalseGraph->RebuildGraph();

	// Open the diff window
	FRevisionInfo TrueRevision;
	TrueRevision.Revision = TEXT("True Branch");
	FRevisionInfo FalseRevision;
	FalseRevision.Revision = TEXT("False Branch");

	const FText WindowTitle = FText::Format(
		LOCTEXT("DiffWindowTitle", "Branch Diff: {0}"),
		FText::FromName(Entry->ParameterName));

	SMaterialDiff::CreateDiffWindow(WindowTitle, FalseGraph, TrueGraph, FalseRevision, TrueRevision);
}

// Stats Table Helpers
struct FStatsTableRow
{
	FText Label;
	TAttribute<FText> TrueValue;
	TAttribute<FText> FalseValue;
	TAttribute<FText> OverheadValue;
};

static TSharedRef<SWidget> BuildStatsTable(const FText& Title, TArray<FStatsTableRow> Rows, float LabelWidth = 100.f, float ColWidth = 90.f)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 2)
		[ 
			SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 9)).Text(Title) 
		]
		// Column headers
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth() 
			[
				SNew(SBox).MinDesiredWidth(LabelWidth) [ SNew(STextBlock) ] 
			]
			+ SHorizontalBox::Slot().AutoWidth() 
			[
				SNew(SBox).MinDesiredWidth(ColWidth) 
				[ 
					SNew(STextBlock).Text(LOCTEXT("Col_True", "True")).ColorAndOpacity(FSlateColor::UseSubduedForeground()) 
				] 
			]
			+ SHorizontalBox::Slot().AutoWidth() 
			[ 
				SNew(SBox).MinDesiredWidth(ColWidth) 
				[ 
					SNew(STextBlock).Text(LOCTEXT("Col_False", "False")).ColorAndOpacity(FSlateColor::UseSubduedForeground()) 
				]
			]
			+ SHorizontalBox::Slot().AutoWidth() 
			[ 
				SNew(SBox).MinDesiredWidth(ColWidth) 
				[ 
					SNew(STextBlock).Text(LOCTEXT("Col_Overhead", "Overhead")).Font(FCoreStyle::GetDefaultFontStyle("Bold", 9)) 
				] 
			]
		];

	for (FStatsTableRow& Row : Rows)
	{
		Box->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth() [ SNew(SBox).MinDesiredWidth(LabelWidth) [ SNew(STextBlock).Text(Row.Label) ] ]
			+ SHorizontalBox::Slot().AutoWidth() [ SNew(SBox).MinDesiredWidth(ColWidth) [ SNew(STextBlock).Text(Row.TrueValue) ] ]
			+ SHorizontalBox::Slot().AutoWidth() [ SNew(SBox).MinDesiredWidth(ColWidth) [ SNew(STextBlock).Text(Row.FalseValue) ] ]
			+ SHorizontalBox::Slot().AutoWidth() [ SNew(SBox).MinDesiredWidth(ColWidth) [ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 9)).Text(Row.OverheadValue) ] ]
		];
	}

	return Box;
}

static FText StatsVal(const TSharedPtr<FPermutationSwitchEntry>& E, int32 FPermutationSwitchEntry::* Field, const FText& Fallback = LOCTEXT("Dash", "-"))
{
	return (E.IsValid() && E.Get()->*Field >= 0) ? FText::AsNumber(E.Get()->*Field) : Fallback;
}

static FText StatsOverhead(const TSharedPtr<FPermutationSwitchEntry>& E, int32 FPermutationSwitchEntry::* FieldA, int32 FPermutationSwitchEntry::* FieldB, const FText& Fallback = LOCTEXT("Dash2", "-"))
{
	if (!E.IsValid() || E.Get()->*FieldA < 0 || E.Get()->*FieldB < 0)
	{
		return Fallback;
	}

	return FText::Format(LOCTEXT("PlusFmt", "+{0}"), FText::AsNumber(FMath::Abs(E.Get()->*FieldA - E.Get()->*FieldB)));
}

void SSwitchDetailPanel::Construct(const FArguments& InArgs)
{
	MaterialPathSoft = InArgs._MaterialPath;
	SwitchName = InArgs._SwitchName;
	WeakValidationGroup = InArgs._ValidationGroup;
	SwitchIndex = InArgs._SwitchIndex;

	ChildSlot
	[
		SNew(SSplitter)
		.Orientation(Orient_Vertical)

		// Top: Switch details
		+ SSplitter::Slot()
		.Value(0.5f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(4, 0, 0, 4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.Text(FText::Format(LOCTEXT("SwitchDetailHeader", "Switch: {0} Details"), FText::FromName(SwitchName)))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
				[
					SNew(SButton)
						.Text(LOCTEXT("GatherExpressions", "Gather Expressions Stats"))
						.ToolTipText(LOCTEXT("GatherExpressionsTooltip", "Gather expression stats for each branch."))
						.IsEnabled_Lambda([this]() { return SwitchEntry.IsValid(); })
						.OnClicked_Lambda([this]()
						{
							ComputeSimpleBranchesComplexity();
							return FReply::Handled();
						})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
				[
					SNew(SButton)
						.Text(LOCTEXT("CompileBranches", "Compile Branches Stats"))
						.ToolTipText(LOCTEXT("CompileBranchesTooltip", "Compile each branch in isolation to get real instruction and texture sample counts."))
						.IsEnabled_Lambda([this]() { return SwitchEntry.IsValid(); })
						.OnClicked_Lambda([this]()
						{
							CompileBranches();
							return FReply::Handled();
						})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
				[
					SNew(SButton)
						.Text(LOCTEXT("DiffBranches", "Diff Branches"))
						.ToolTipText(LOCTEXT("DiffBranchesTooltip", "Open a material graph diff showing True vs False branch."))
						.IsEnabled_Lambda([this]() { return SwitchEntry.IsValid(); })
						.OnClicked_Lambda([this]()
						{
							DiffBranches();
							return FReply::Handled();
						})
				]
			]
			+ SVerticalBox::Slot().FillHeight(1.f).Padding(4, 4, 0, 0)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)

					// Permutations row
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 9)).Text(LOCTEXT("PermsLabel", "Permutations created: "))
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(STextBlock).Text_Lambda([this]()
							{
								return SwitchEntry.IsValid() && SwitchEntry->CreatedPermutations >= 0
									? FText::AsNumber(SwitchEntry->CreatedPermutations)
									: LOCTEXT("Pending", "-");
							})
						]
					]

					// Heuristic stats table
					+ SVerticalBox::Slot().AutoHeight()
					[
						BuildStatsTable(LOCTEXT("HeuristicHeader", "Expression Count"), {
							{ LOCTEXT("ExprRow", "Expressions:"),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::TrueBranchExprCount); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::FalseBranchExprCount); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsOverhead(SwitchEntry, &FPermutationSwitchEntry::TrueBranchExprCount, &FPermutationSwitchEntry::FalseBranchExprCount); })
							},
							{ LOCTEXT("TexRow", "Tex Samples:"),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::TrueBranchTexSamples); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::FalseBranchTexSamples); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsOverhead(SwitchEntry, &FPermutationSwitchEntry::TrueBranchTexSamples, &FPermutationSwitchEntry::FalseBranchTexSamples); })
							}
						})
					]

					// Compiled stats table
					+ SVerticalBox::Slot().AutoHeight()
					[
						BuildStatsTable(LOCTEXT("CompiledHeader", "Compiled Stats"), {
							{ LOCTEXT("InstrRow", "Instructions:"),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::TrueBranchInstructions, LOCTEXT("EM", "—")); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::FalseBranchInstructions, LOCTEXT("EM2", "—")); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsOverhead(SwitchEntry, &FPermutationSwitchEntry::TrueBranchInstructions, &FPermutationSwitchEntry::FalseBranchInstructions, LOCTEXT("EM3", "—")); })
							},
							{ LOCTEXT("TexRow2", "Tex Samples:"),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::TrueBranchCompiledTexSamples, LOCTEXT("EM4", "—")); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsVal(SwitchEntry, &FPermutationSwitchEntry::FalseBranchCompiledTexSamples, LOCTEXT("EM5", "—")); }),
								TAttribute<FText>::CreateLambda([this]() { return StatsOverhead(SwitchEntry, &FPermutationSwitchEntry::TrueBranchCompiledTexSamples, &FPermutationSwitchEntry::FalseBranchCompiledTexSamples, LOCTEXT("EM6", "—")); })
							}
						})
					]
				]
			]
		]

		// Bottom: Collapsible MIs
		+ SSplitter::Slot()
			.Value(0.5f)
			[
				SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(4, 0, 0, 4)
					[
						SAssignNew(MIHeaderTextBlock, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
							.Text(LOCTEXT("MIPanelLoading", "Loading..."))
					]
					+ SVerticalBox::Slot().FillHeight(1.f)
					[
						SAssignNew(MIListView, SListView<TSharedPtr<FCollapsibleMIEntry>>)
							.SelectionMode(ESelectionMode::None)
							.ListItemsSource(&CollapsibleMIs)
							.OnGenerateRow(this, &SSwitchDetailPanel::OnGenerateMIRow)
					]
			]
	];

	// Run analysis immediately
	PerformAnalysis();
}

bool SSwitchDetailPanel::RemoveAnalyzedSwitch(TArray<uint32>& InSwitches)
{
	bool AnalyzedSwitchValue = false;

	const uint32 DwordIndex = SwitchIndex / 32;
	const uint32 BitIndex = SwitchIndex % 32;
	if (DwordIndex < (uint32)InSwitches.Num())
	{
		AnalyzedSwitchValue = (InSwitches[DwordIndex] & (1u << BitIndex)) != 0;
		InSwitches[DwordIndex] &= ~(1u << BitIndex);
	}

	return AnalyzedSwitchValue;
}

void SSwitchDetailPanel::PerformAnalysis()
{
	if (SwitchIndex == INDEX_NONE)
	{
		UE_LOG(LogMaterialValidation, Warning, TEXT("SSwitchDetailPanel: Switch '%s' not found in material."), *SwitchName.ToString());
		return;
	}

	SwitchEntry = MakeShared<FPermutationSwitchEntry>();
	SwitchEntry->ParameterName = SwitchName;

	const FString MaterialPathStr = MaterialPathSoft.GetAssetPathString();
	const UMaterialValidationGroup* ValidationGroup = WeakValidationGroup.Get();

	if(!ValidationGroup)
	{
		return;
	}

	FMaterialDatabaseAssetHierarchyInfo AssetInfo;
	UMaterialValidationLibrary::GetMaterialHierarchyInfo(ValidationGroup, MaterialPathSoft, AssetInfo);

	TArray<uint32> AllHashes;

	struct FMIVal
	{
		FString Path;
		bool bVal;
	};

	TMap<uint32, TArray<FMIVal>> PermutationsToAssets;
	int32 NumCollapsiblePermutations = 0;

	const int32 NumMaterialInstances = AssetInfo.MaterialPaths.Num();
	for (int32 Index = 0; Index < NumMaterialInstances; ++Index)
	{
		const FString& MIPath = AssetInfo.MaterialPaths[Index].GetAssetPathString();

		if (AssetInfo.MaterialAssetDatas.IsValidIndex(Index))
		{
			FMaterialValidationAssetData_MaterialInstance MIData = AssetInfo.MaterialAssetDatas[Index];
			const bool bMISwitchValue = RemoveAnalyzedSwitch(MIData.StaticSwitchOverrideValues);
			const uint32 MIHash = MaterialValidation::BuildPermutationHash(MIData);

			TArray<FMIVal>& HashArray = PermutationsToAssets.FindOrAdd(MIHash);
			HashArray.Add({ MIPath, bMISwitchValue });
		}
	}

	for (const auto& KVP : PermutationsToAssets)
	{
		const TArray<FMIVal>& PermutationAssets = KVP.Value;

		// Go once through and check if opposite values exist
		bool bFoundFalse = false;
		bool bFoundTrue = false;
		for (const FMIVal& Asset : PermutationAssets)
		{
			bFoundFalse |= Asset.bVal == false;
			bFoundTrue |= Asset.bVal == true;

			if (bFoundFalse && bFoundTrue)
			{
				break;
			}
		}

		if (!(bFoundFalse && bFoundTrue))
		{
			continue;
		}

		++NumCollapsiblePermutations;

		TSharedPtr<FCollapsibleMIEntry> CollapsibleEntryHeader = MakeShared<FCollapsibleMIEntry>();
		CollapsibleEntryHeader->bIsGroupHeader = true; 
		CollapsibleEntryHeader->GroupMICount = PermutationAssets.Num();
		CollapsibleMIs.Add(CollapsibleEntryHeader);

		for (const FMIVal& Asset : PermutationAssets)
		{
			TSharedPtr<FCollapsibleMIEntry> CollapsibleEntry = MakeShared<FCollapsibleMIEntry>();
			CollapsibleEntry->AssetPath = Asset.Path; 
			CollapsibleEntry->bSwitchValue = Asset.bVal;
			CollapsibleMIs.Add(CollapsibleEntry);
		}
	}

	SwitchEntry->CreatedPermutations = PermutationsToAssets.Num();

	if (MIHeaderTextBlock.IsValid())
	{
		MIHeaderTextBlock->SetText(NumCollapsiblePermutations > 0
			? FText::Format(LOCTEXT("MIPanelHeader", "Collapsible Permutations ({0})"), FText::AsNumber(NumCollapsiblePermutations))
			: LOCTEXT("MIPanelNone", "No collapsible Permutations for this switch"));
	}

	if (MIListView.IsValid()) 
	{
		MIListView->RebuildList();
	}
}

void SSwitchDetailPanel::CountBranchExpressions(
	const FExpressionInput& Input,
	int32& OutExprCount,
	int32& OutTexSampleCount)
{
	if (!Input.Expression)
	{
		return;
	}

	UMaterial* OwnerMaterial = Input.Expression->Material;
	if (!OwnerMaterial)
	{
		// Try to find the material via the expression's outer chain
		OwnerMaterial = Input.Expression->GetTypedOuter<UMaterial>();
	}

	if (OwnerMaterial)
	{
		TSet<FExpressionInput*> ProcessedInputs;
		TSet<UMaterialExpression*> ReachableExpressions;

		OwnerMaterial->RecursiveGetExpressionChain(
			Input.Expression,
			ProcessedInputs,
			ReachableExpressions,
			nullptr,                          // No static parameter set — follow all branches
			ERHIFeatureLevel::SM5,
			EMaterialQualityLevel::High,
			ERHIShadingPath::Deferred,
			SF_NumFrequencies,                // All shader frequencies
			MP_MAX,                           // All properties
			true);                            // Recurse into material functions

		OutExprCount = ReachableExpressions.Num();
		OutTexSampleCount = 0;
		for (const UMaterialExpression* Expr : ReachableExpressions)
		{
			if (Expr && Expr->IsA(UMaterialExpressionTextureSample::StaticClass()))
			{
				++OutTexSampleCount;
			}
		}
	}
}

/**
 * Trace from an expression input backwards through the graph to find the
 * UMaterialExpressionStaticBoolParameter that drives it.
 * Handles reroute nodes, named reroutes, and function call boundaries.
 * Returns NAME_None if no static bool parameter is found.
 */
static FName TraceToStaticBoolParameterName(const FExpressionInput& Input, int32 MaxDepth = 20)
{
	if (MaxDepth <= 0)
	{
		return NAME_None;
	}

	FExpressionInput Traced = Input.GetTracedInput();
	UMaterialExpression* Expr = Traced.Expression;
	if (!Expr)
	{
		return NAME_None;
	}

	// Direct hit: found a StaticBoolParameter (or its StaticSwitchParameter subclass)
	if (UMaterialExpressionStaticBoolParameter* BoolParam = Cast<UMaterialExpressionStaticBoolParameter>(Expr))
	{
		return BoolParam->GetParameterName();
	}

	// Through a function call: trace into the function via the FunctionOutput node
	if (UMaterialExpressionMaterialFunctionCall* FuncCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expr))
	{
		const int32 OutputIdx = Traced.OutputIndex;
		if (FuncCall->FunctionOutputs.IsValidIndex(OutputIdx))
		{
			UMaterialExpressionFunctionOutput* FuncOutput = FuncCall->FunctionOutputs[OutputIdx].ExpressionOutput;
			if (FuncOutput)
			{
				return TraceToStaticBoolParameterName(FuncOutput->A, MaxDepth - 1);
			}
		}
		return NAME_None;
	}

	// Generic: if the expression has exactly one connected input, follow it.
	// This handles cases like math nodes, reroutes, etc. that might sit between
	// the bool param and the switch.
	FExpressionInput* SingleConnectedInput = nullptr;
	int32 ConnectedCount = 0;
	for (FExpressionInputIterator It(Expr); It; ++It)
	{
		if (It.Input && It.Input->Expression)
		{
			SingleConnectedInput = It.Input;
			++ConnectedCount;
		}
	}

	if (ConnectedCount == 1 && SingleConnectedInput)
	{
		return TraceToStaticBoolParameterName(*SingleConnectedInput, MaxDepth - 1);
	}

	return NAME_None;
}


bool SSwitchDetailPanel::FindBranchExpressions(UMaterialExpression*& OutTrueExpr, int32& OutTrueIdx, UMaterialExpression*& OutFalseExpr, int32& OutFalseIdx) const
{
	// TODO: Handle multiple Static Switch Parameters with the same name.

	UMaterial* Mat = LoadedMaterial.Get();
	if (!Mat)
	{
		return false;
	}

	TArray<UMaterialExpressionStaticSwitchParameter*> SPs;
	Mat->GetAllExpressionsInMaterialAndFunctionsOfType(SPs);

	for (UMaterialExpressionStaticSwitchParameter* Expr : SPs)
	{
		if (Expr && Expr->GetParameterName() == SwitchName)
		{
			OutTrueExpr = Expr->A.Expression; OutTrueIdx = Expr->A.OutputIndex;
			OutFalseExpr = Expr->B.Expression; OutFalseIdx = Expr->B.OutputIndex;
			return true;
		}
	}

	TArray<UMaterialExpressionStaticSwitch*> SSs;
	Mat->GetAllExpressionsInMaterialAndFunctionsOfType(SSs);
	for (auto* Sw : SSs)
	{
		if (Sw && TraceToStaticBoolParameterName(Sw->Value) == SwitchName)
		{
			OutTrueExpr = Sw->A.Expression; OutTrueIdx = Sw->A.OutputIndex;
			OutFalseExpr = Sw->B.Expression; OutFalseIdx = Sw->B.OutputIndex;
			return true;
		}
	}
	return false;
}

void SSwitchDetailPanel::ComputeSimpleBranchesComplexity()
{
	if (!LoadMaterial())
	{
		return;
	}

	int32 TrueIdx = 0;
	UMaterialExpression* TrueExpr = nullptr;

	int32 FalseIdx = 0;
	UMaterialExpression* FalseExpr = nullptr;

	if (FindBranchExpressions(TrueExpr, TrueIdx, FalseExpr, FalseIdx))
	{
		// True Input
		{
			SwitchEntry->TrueBranchExprCount = 0;
			SwitchEntry->TrueBranchTexSamples = 0;
			FExpressionInput TrueInput;
			TrueInput.Expression = TrueExpr;
			TrueInput.OutputIndex = TrueIdx;
			SSwitchDetailPanel::CountBranchExpressions(TrueInput, SwitchEntry->TrueBranchExprCount, SwitchEntry->TrueBranchTexSamples);
		}

		// False Input
		{
			SwitchEntry->FalseBranchExprCount = 0;
			SwitchEntry->FalseBranchTexSamples = 0;
			FExpressionInput FalseInput;
			FalseInput.Expression = FalseExpr;
			FalseInput.OutputIndex = FalseIdx;
			SSwitchDetailPanel::CountBranchExpressions(FalseInput, SwitchEntry->FalseBranchExprCount, SwitchEntry->FalseBranchTexSamples);
		}

		SwitchEntry->DynamicOverheadExpr = FMath::Abs(SwitchEntry->TrueBranchExprCount - SwitchEntry->FalseBranchExprCount);
		SwitchEntry->DynamicOverheadTexSamples = FMath::Abs(SwitchEntry->TrueBranchTexSamples - SwitchEntry->FalseBranchTexSamples);
	}
}

bool SSwitchDetailPanel::LoadMaterial()
{
	if (!LoadedMaterial.IsValid())
	{
		LoadedMaterial = Cast<UMaterial>(MaterialPathSoft.TryLoad());
		
		if (!LoadedMaterial.IsValid())
		{
			UE_LOG(LogMaterialValidation, Warning, TEXT("SSwitchDetailPanel: Failed to load material: %s"), *MaterialPathSoft.ToString());
			return false;
		}
	}

	return LoadedMaterial != nullptr;
}

void SSwitchDetailPanel::CompileBranches()
{
	if (!LoadMaterial())
	{
		return;
	}

	UMaterial* Mat = LoadedMaterial.Get();
	if (!Mat || !SwitchEntry.IsValid())
	{
		return;
	}

	UMaterialExpression* TE = nullptr; 
	int32 TI = 0;
	UMaterialExpression* FE = nullptr; 
	int32 FI = 0;
	if (FindBranchExpressions(TE, TI, FE, FI))
	{
		SSwitchDetailPanel::CompileBranchStats(SwitchEntry, Mat, TE, TI, FE, FI);
	}
}

void SSwitchDetailPanel::DiffBranches()
{
	if (!LoadMaterial())
	{
		return;
	}

	UMaterial* Mat = LoadedMaterial.Get();
	if (!Mat || !SwitchEntry.IsValid())
	{
		return;
	}

	UMaterialExpression* TE = nullptr; int32 TI = 0;
	UMaterialExpression* FE = nullptr; int32 FI = 0;

	if (FindBranchExpressions(TE, TI, FE, FI))
	{
		SSwitchDetailPanel::OpenBranchDiffWindow(SwitchEntry, Mat, TE, TI, FE, FI);
	}
}

TSharedRef<ITableRow> SSwitchDetailPanel::OnGenerateMIRow(TSharedPtr<FCollapsibleMIEntry> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	if (Item->bIsGroupHeader)
	{
		return
			SNew(STableRow<TSharedPtr<FCollapsibleMIEntry>>, OwnerTable)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("GroupHeader", "\x25BC  2 permutations \x2192 1  ({0} instances)"), FText::AsNumber(Item->GroupMICount)))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
				.ColorAndOpacity(FSlateColor(FLinearColor(0.4f, 0.7f, 1.0f)))
				.Margin(FMargin(4, 4, 4, 2))
			];
	}

	const FLinearColor Clr = Item->bSwitchValue ? FLinearColor(0.1f, 1.0f, 0.1f) : FLinearColor(1.0f, 0.15f, 0.15f);
	return 
		SNew(STableRow<TSharedPtr<FCollapsibleMIEntry>>, OwnerTable)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(20, 0, 6, 0)
			[
				SNew(SImage).Image(FAppStyle::GetBrush("WhiteBrush")).ColorAndOpacity(Clr).DesiredSizeOverride(FVector2D(10.f, 10.f)) 
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(Item->AssetPath)).ColorAndOpacity(FLinearColor::White) 
			]
		];
}

#undef LOCTEXT_NAMESPACE
