// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Views/SListView.h"
#include "Materials/MaterialParameters.h"

class UMaterial;
class UMaterialExpression;

/** Describes a single static switch and its permutation impact. */
struct FPermutationSwitchEntry
{
	/** Parameter name of this static switch. */
	FName ParameterName;

	/** Number of permutations created by this switch. -1 if MI analysis not yet run. */
	int32 CreatedPermutations = -1;

	/** Expression count reachable from the True (A) branch. -1 if not computed. */
	int32 TrueBranchExprCount = -1;
	/** Expression count reachable from the False (B) branch. -1 if not computed. */
	int32 FalseBranchExprCount = -1;
	/** Texture sample count reachable from the True (A) branch. */
	int32 TrueBranchTexSamples = -1;
	/** Texture sample count reachable from the False (B) branch. */
	int32 FalseBranchTexSamples = -1;
	/** Extra expression overhead if converted to dynamic (max - min). */
	int32 DynamicOverheadExpr = -1;
	/** Extra texture sample overhead if converted to dynamic (max - min). */
	int32 DynamicOverheadTexSamples = -1;

	/** Compiled instruction count for True (A) branch. -1 if not compiled. */
	int32 TrueBranchInstructions = -1;
	/** Compiled instruction count for False (B) branch. */
	int32 FalseBranchInstructions = -1;
	/** Compiled texture sample count for True (A) branch. */
	int32 TrueBranchCompiledTexSamples = -1;
	/** Compiled texture sample count for False (B) branch. */
	int32 FalseBranchCompiledTexSamples = -1;
};

/** An entry in the right-side MI panel. Can be a group header or an MI path. */
struct FCollapsibleMIEntry
{
	/** True if this is a group header row, false if it's an MI path row. */
	bool bIsGroupHeader = false;

	/** For group headers: total MIs in this group. */
	int32 GroupMICount = 0;

	/** For MI rows: the asset path. */
	FString AssetPath;

	/** For MI rows: the value of the selected switch on this MI. */
	bool bSwitchValue = false;
};

/**
 * Standalone detail panel for a single static switch.
 * Given a material path and switch name, loads the material, discovers all MIs,
 * computes collapsible groups, and shows branch complexity.
 */
class SSwitchDetailPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSwitchDetailPanel) {}
		SLATE_ARGUMENT(FSoftObjectPath, MaterialPath)
		SLATE_ARGUMENT(FName, SwitchName)
		SLATE_ARGUMENT(int32, SwitchIndex)
		SLATE_ARGUMENT(TWeakObjectPtr<class UMaterialValidationGroup>, ValidationGroup)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	bool RemoveAnalyzedSwitch(TArray<uint32>& InSwitches);

	/**
	 * Compile each branch of a static switch in isolation to get real instruction/texture counts.
	 * Creates temporary preview materials, connects each branch expression to the emissive output,
	 * compiles, and extracts stats from the FMaterialResource.
	 */
	static void CompileBranchStats(TSharedPtr<FPermutationSwitchEntry>& Entry, UMaterial* SourceMaterial, UMaterialExpression* TrueBranchExpr, int32 TrueOutputIndex, UMaterialExpression* FalseBranchExpr, int32 FalseOutputIndex);

	/** Create two preview materials from branches of a switch and open a diff window. */
	static void OpenBranchDiffWindow(TSharedPtr<FPermutationSwitchEntry> Entry, UMaterial* SourceMaterial, UMaterialExpression* TrueBranchExpr, int32 TrueOutputIndex, UMaterialExpression* FalseBranchExpr, int32 FalseOutputIndex);

	/** Recursively count expressions and texture samples reachable from an input. */
	static void CountBranchExpressions(
		const struct FExpressionInput& Input,
		int32& OutExprCount,
		int32& OutTexSampleCount);

private:
	/** Run the lightweight analysis. Uses cached validation data. */
	void PerformAnalysis();

	/** Compile each branch in isolation for real instruction counts. */
	void CompileBranches();

	/** Open a diff window comparing the two branches. */
	void DiffBranches();

	/** Find the switch expression's A/B branch expressions. Returns false if not found. */
	bool FindBranchExpressions(UMaterialExpression*& OutTrueExpr, int32& OutTrueIdx, UMaterialExpression*& OutFalseExpr, int32& OutFalseIdx) const;

	/**  Compute branch expression complexity by counting expression types */
	void ComputeSimpleBranchesComplexity();

	/** Loads the base material for advanced functionality */
	bool LoadMaterial();

	TSharedRef<ITableRow> OnGenerateMIRow(TSharedPtr<FCollapsibleMIEntry> Item, const TSharedRef<STableViewBase>& OwnerTable);

	// Config data
	FSoftObjectPath MaterialPathSoft;
	FName SwitchName;
	int32 SwitchIndex = INDEX_NONE;
	TWeakObjectPtr<class UMaterialValidationGroup> WeakValidationGroup;

	TSharedPtr<FPermutationSwitchEntry> SwitchEntry;
	TWeakObjectPtr<UMaterial> LoadedMaterial;

	// UI
	TSharedPtr<STextBlock> MIHeaderTextBlock;
	TSharedPtr<SListView<TSharedPtr<FCollapsibleMIEntry>>> MIListView;
	TArray<TSharedPtr<FCollapsibleMIEntry>> CollapsibleMIs;
};

