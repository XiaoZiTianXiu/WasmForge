// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Promises/Derivation/RigPromiseByteCodeDerivation.h"

#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Misc/AssertionMacros.h"
#include "RigVMCore/RigVMByteCode.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMStringUtils.h"
#include "UObject/StructOnScope.h"
#include "Units/Execution/RigUnit_DynamicHierarchy.h"
#include "Units/Execution/RigUnit_PrepareForExecution.h"

namespace UE::ControlRigEditor::Promises::Private
{
	/**
	 * One branch arm a spawn sits inside.
	 *
	 * Identifies the arm rather than recording that one exists: guaranteeing an element needs to know it
	 * was spawned in every arm, which a bool cannot say.
	 *
	 * Never leaves this derivation. Its instruction indices are compile-local -- recompiling renumbers them.
	 */
	struct FRigPromiseBranchBlock
	{
		FRigPromiseBranchBlock() = default;

		FRigPromiseBranchBlock(
			const FName& InLabel,
			const int32 InBranchInstruction,
			const int32 InFirstInstruction,
			const int32 InLastInstruction)
			: Label(InLabel)
			, BranchInstruction(InBranchInstruction)
			, FirstInstruction(InFirstInstruction)
			, LastInstruction(InLastInstruction)
		{
		}

		/** The arm's label, e.g. the true or the false side of a branch. */
		const FName& GetLabel() const { return Label; }

		int32 GetBranchInstruction() const { return BranchInstruction; }

		int32 GetFirstInstruction() const { return FirstInstruction; }

		int32 GetLastInstruction() const { return LastInstruction; }

		/** Whether both arms belong to one branch, by the branch instruction the byte code records. */
		bool SharesBranchWith(const FRigPromiseBranchBlock& InOther) const
		{
			return BranchInstruction != INDEX_NONE &&
				BranchInstruction == InOther.BranchInstruction &&
				Label != InOther.Label;
		}

		/**
		 * Whether this arm encloses the other.
		 *
		 * Reflexive, so NOT a sort comparator -- order arms by FirstInstruction ascending then
		 * LastInstruction descending instead.
		 */
		bool Encloses(const FRigPromiseBranchBlock& InOther) const
		{
			return FirstInstruction <= InOther.FirstInstruction && LastInstruction >= InOther.LastInstruction;
		}

		bool operator==(const FRigPromiseBranchBlock& InOther) const
		{
			return Label == InOther.Label &&
				BranchInstruction == InOther.BranchInstruction &&
				FirstInstruction == InOther.FirstInstruction &&
				LastInstruction == InOther.LastInstruction;
		}

		friend uint32 GetTypeHash(const FRigPromiseBranchBlock& InBlock)
		{
			return HashCombine(
				HashCombine(GetTypeHash(InBlock.Label), GetTypeHash(InBlock.BranchInstruction)),
				HashCombine(GetTypeHash(InBlock.FirstInstruction), GetTypeHash(InBlock.LastInstruction)));
		}

	private:
		FName Label;
		int32 BranchInstruction = INDEX_NONE;
		int32 FirstInstruction = INDEX_NONE;
		int32 LastInstruction = INDEX_NONE;
	};

	/**
	 * Holds the bounds of a contiguous block of bytecode instructions that form one
	 * logical unit (a construction event or callable body).
	 */
	struct FRigPromiseInstructionRegion
	{
		int32 FirstInstruction = INDEX_NONE;
		int32 LastInstruction = INDEX_NONE;

		bool Contains(const int32 InInstructionIndex) const
		{
			return InInstructionIndex >= FirstInstruction && InInstructionIndex <= LastInstruction;
		}
	};

	/** A call path with its execution constraints */
	struct FRigPromiseSpawnChain
	{
		/** The model objects reaching the spawn, which the route is built from. */
		TArray<TWeakObjectPtr<UObject>> CallSubjects;

		/** The instructions reaching the spawn, construction entry first. */
		TArray<int32> CallPathInstructions;

		/**
		 * The branch arms enclosing the spawn, outermost first, accumulated down the call path.
		 *
		 * Accumulated because a callable invoked from inside a branch spawns conditionally even though
		 * nothing in its own body is.
		 */
		TArray<FRigPromiseBranchBlock> BranchBlocks;

		bool bConditional = false;
		bool bRepeatable = false;
	};

	using FRigPromiseInstructionSuccessors = TArray<int32, TInlineAllocator<2>>;

	/** Returns the Name pin's default value if it holds a static name, NAME_None otherwise. */
	static FName FindStaticNamePinValue(const URigVMPin* InNamePin)
	{
		if (!InNamePin || 
			!InNamePin->GetSourceLinks(true).IsEmpty() ||
			InNamePin->IsBoundToVariable())
		{
			return NAME_None;
		}
		const FName Name(*InNamePin->GetDefaultValue());
		return Name.IsNone() ? NAME_None : Name;
	}

	/** Returns a label for a spawn whose element name is generated, built from the nodes reaching it. */
	static FName BuildGeneratedSpawnLabel(
		const TConstArrayView<TWeakObjectPtr<UObject>> InCallSubjects,
		const URigVMNode& InSpawnNode)
	{
		TArray<FString> Parts;
		Parts.Reserve(InCallSubjects.Num() + 1);

		for (const TWeakObjectPtr<UObject>& Entry : InCallSubjects)
		{
			const URigVMNode* const Node = Cast<URigVMNode>(Entry.Get());
			if (!Node || Node == &InSpawnNode)
			{
				continue;
			}

			const URigVMGraph* const OwningGraph = Node->GetGraph();
			if (OwningGraph && OwningGraph->IsA<URigVMFunctionLibrary>())
			{
				continue;
			}

			// A node reached twice in one chain contributes nothing the first occurrence did not.
			const FString NodeName = Node->GetName();
			if (Parts.IsEmpty() || Parts.Last() != NodeName)
			{
				Parts.Add(NodeName);
			}
		}

		Parts.Add(InSpawnNode.GetName());

		return FName(*RigVMStringUtils::JoinNodePath(Parts));
	}

	/** Walks bytecode regions and derives spawn promises from hierarchy add units and conditional/repeatable execution paths. */
	class FRigPromiseByteCodeWalker
	{
	public:
		FRigPromiseByteCodeWalker(const FRigVMByteCode& InByteCode, const FRigVMInstructionArray& InInstructions)
			: ByteCode(InByteCode)
			, Instructions(InInstructions)
		{
		}

		/**
		 * Returns the control flow node a branch instruction belongs to, null where the branch belongs to
		 * no node or to one that selects a value rather than gating a block.
		 *
		 * Searches back from the JumpToBranch, because the compiler sets the subject on the node's Execute
		 * op instead. IsControlFlowNode rather than a script-struct test: a switch is a dispatch, not a
		 * unit node.
		 */
		const URigVMNode* FindControlFlowNode(const int32 InBranchInstruction) const
		{
			for (int32 InstructionIndex = InBranchInstruction; InstructionIndex >= 0; InstructionIndex--)
			{
				const URigVMNode* const Node = Cast<URigVMNode>(ByteCode.GetSubjectForInstruction(InstructionIndex));
				if (!Node)
				{
					continue;
				}

				// The nearest subject or nothing: a branch entry belongs to the node that emitted it, so
				// a value-selecting If or Select answers null here rather than the search running past
				// it into whatever precedes it.
				return Node->IsControlFlowNode() ? Node : nullptr;
			}

			return nullptr;
		}

		/** Walks from each entry instruction and returns all derived promises. */
		FRigPromiseByteCodeDerivationResult WalkEntries(TConstArrayView<int32> InEntryInstructions)
		{
			// Off the branch table, not the walk: an empty arm is never stepped into, and it is exactly
			// what stops a sibling's spawn being guaranteed.
			for (int32 BranchIndex = 0; BranchIndex < ByteCode.NumBranches(); BranchIndex++)
			{
				const FRigVMBranchInfo& BranchInfo = ByteCode.GetBranch(BranchIndex);
				if (BranchInfo.Label == FRigVMStruct::ControlFlowCompletedName)
				{
					continue;
				}

				// Keeps an If or a Select out of the merge pool: it selects a value rather than gating a
				// block, so its branch entries are not alternatives anything can be merged across.
				const URigVMNode* const ControlFlowNode = FindControlFlowNode(BranchInfo.InstructionIndex);
				if (!ControlFlowNode)
				{
					continue;
				}

				// A loop's arms are iterations, not alternatives, so merging across a slice would guarantee
				// an element a zero-count loop never produces.
				if (ControlFlowNode->IsControlFlowBlockSliced(BranchInfo.Label))
				{
					continue;
				}

				BranchBlocks.AddUnique(FRigPromiseBranchBlock(
					BranchInfo.Label, BranchInfo.InstructionIndex,
					BranchInfo.FirstInstruction, BranchInfo.LastInstruction));

				BranchNodes.FindOrAdd(BranchInfo.InstructionIndex, FSoftObjectPath(ControlFlowNode));
			}

			for (const int32 EntryInstruction : InEntryInstructions)
			{
				// Contains is the only filter on a successor, so the entry bounds what the walk may index.
				if (!Instructions.IsValidIndex(EntryInstruction))
				{
					continue;
				}

				// The entry opens every call path, so a spawn reached from two events stays two promises
				FRigPromiseSpawnChain EntryChain;
				EntryChain.CallPathInstructions.Add(EntryInstruction);

				WalkRegion(FRigPromiseInstructionRegion{ EntryInstruction, Instructions.Num() - 1 }, EntryChain);
			}
			return Result;
		}

		/** Folds each branch's alternatives into one promise. Call once WalkEntries has run. */
		void MergeWalkedAlternatives(TArray<FRigPromise>& InOutPromises);

	private:
		/** Traverses all instructions in the region starting from the first and derives promises. */
		void WalkRegion(const FRigPromiseInstructionRegion& InRegion, const FRigPromiseSpawnChain& InChain)
		{
			TSet<int32> VisitedInstructions;
			TArray<int32> PendingInstructions({ InRegion.FirstInstruction });

			while (!PendingInstructions.IsEmpty())
			{
				const int32 InstructionIndex = PendingInstructions.Pop(EAllowShrinking::No);
				if (VisitedInstructions.Contains(InstructionIndex))
				{
					continue;
				}

				VisitedInstructions.Add(InstructionIndex);

				VisitInstruction(InRegion, InChain, InstructionIndex);

				PendingInstructions.Append(GetSuccessors(InRegion, InstructionIndex));
			}
		}

		/** Processes an instruction: walks callables or derives spawn promises from nodes that can add elements to the rig. */
		void VisitInstruction(const FRigPromiseInstructionRegion& InRegion, const FRigPromiseSpawnChain& InChain, const int32 InInstructionIndex)
		{
			if (Instructions[InInstructionIndex].OpCode == ERigVMOpCode::InvokeCallable)
			{
				WalkCallable(InRegion, InChain, InInstructionIndex);
				return;
			}

			// Skip every opcode but Execute, so one spawn yields one promise. A node is also the subject of
			// the copy ops feeding its input sub-pins and of the ops bracketing its traits.
			if (Instructions[InInstructionIndex].OpCode != ERigVMOpCode::Execute)
			{
				return;
			}

			const URigVMUnitNode* const UnitNode = Cast<URigVMUnitNode>(ByteCode.GetSubjectForInstruction(InInstructionIndex));
			const UScriptStruct* const UnitStruct = UnitNode ? UnitNode->GetScriptStruct() : nullptr;
			if (!UnitStruct || !UnitStruct->IsChildOf(FRigUnit_DynamicHierarchyBaseMutable::StaticStruct()))
			{
				return;
			}

			// Report removed spawn nodes in the result, they won't yield a promise anymore.
			const bool bCanRemoveElements = 
				UnitStruct->IsChildOf(FRigUnit_HierarchyRemoveElement::StaticStruct()) ||
				UnitStruct->IsChildOf(FRigUnit_HierarchyReset::StaticStruct());
			if (bCanRemoveElements)
			{
				Result.RemoveNodes.AddUnique(FSoftObjectPath(UnitNode));
			}

			const FStructOnScope UnitInstance(UnitStruct);
			const FRigUnit_DynamicHierarchyBaseMutable* const HierarchyUnit = reinterpret_cast<const FRigUnit_DynamicHierarchyBaseMutable*>(UnitInstance.GetStructMemory());
			if (!HierarchyUnit->CanSpawnElements())
			{
				return;
			}

			const bool bImportsFromSkeleton = UnitStruct->IsChildOf(FRigUnit_HierarchyImportFromSkeleton::StaticStruct());
			if (bImportsFromSkeleton)
			{
				Result.ImportNodes.AddUnique(FSoftObjectPath(UnitNode));
			}

			const bool bAddsElement = UnitStruct->IsChildOf(FRigUnit_HierarchyAddElement::StaticStruct());

			if (!bImportsFromSkeleton && !ensureMsgf(bAddsElement,
				TEXT("The promise derivation cannot read the spawning unit %s"), *UnitStruct->GetName()))
			{
				return;
			}

			// An import creates more than one element type and carries none of them, so it promises bones.
			const ERigElementType ElementType = bImportsFromSkeleton ?
				ERigElementType::Bone :
				static_cast<const FRigUnit_HierarchyAddElement*>(HierarchyUnit)->GetElementTypeToSpawn();

			// Report a spawning unit carrying no element type, so it fails loudly here instead of being
			// dropped by the check below with no promise and no diagnostic.
			ensureMsgf(ElementType != ERigElementType::None,
				TEXT("The spawning unit %s does not state the element type it spawns, so it cannot be promised. Override GetElementTypeToSpawn()."),
				*UnitStruct->GetName());

			if (!UE::ControlRig::Promises::IsPromisableElementType(ElementType))
			{
				return;
			}

			const FRigPromiseSpawnChain SiteChain = ExtendChain(InRegion, InChain, InInstructionIndex);

			const FRigPromiseSpawnSite SpawnSite(
				FRigSpawnCallPath(SiteChain.CallPathInstructions),
				!SiteChain.BranchBlocks.IsEmpty(),
				FRigPromiseNodePath(SiteChain.CallSubjects));

			FName ElementName = FindStaticNamePinValue(UnitNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigUnit_HierarchyAddElement, Name)));
			if (ElementName.IsNone())
			{
				// Built from the nodes reaching the spawn, not from the spawn node alone.
				ElementName = BuildGeneratedSpawnLabel(SiteChain.CallSubjects, *UnitNode);
			}

			const bool bOpenRange = bImportsFromSkeleton || SiteChain.bRepeatable;

			FRigPromise& Promise = Result.Promises.AddDefaulted_GetRef();
			Promise.ElementType = ElementType;

			// Invalid is what a unit spawning something other than a control reports, and the promise says
			// that by carrying no control type at all rather than by naming the enum's terminator.
			if (bAddsElement)
			{
				const ERigControlType SpawnedControlType =
					static_cast<const FRigUnit_HierarchyAddElement*>(HierarchyUnit)->GetControlTypeToSpawn();

				if (SpawnedControlType != ERigControlType::Invalid)
				{
					Promise.ControlType = SpawnedControlType;
				}
			}

			Promise.SpawnSites.Add(SpawnSite);
			Promise.MinCount = bOpenRange ? 0 : 1;
			Promise.MaxCount = bOpenRange ? TOptional<int32>() : TOptional<int32>(1);
			Promise.Label = ElementName;

			// Indexed alike with Result.Promises, and beside them rather than on them: the arms are
			// compile-local, so nothing reaching the store may carry them.
			BranchBlocksPerPromise.Add(SiteChain.BranchBlocks);

			Promise.DerivedName = ElementName;

			Promise.bWithImportSkeletonNode = bImportsFromSkeleton;
		}

		/** Returns instructions reachable from this one, filtered to the region. */
		FRigPromiseInstructionSuccessors GetSuccessors(const FRigPromiseInstructionRegion& InRegion, const int32 InInstructionIndex) const
		{
			const FRigVMInstruction& Instruction = Instructions[InInstructionIndex];
			FRigPromiseInstructionSuccessors Successors;

			switch (Instruction.OpCode)
			{
				case ERigVMOpCode::Exit:
					break;
				case ERigVMOpCode::JumpAbsolute:
				case ERigVMOpCode::JumpForward:
				case ERigVMOpCode::JumpBackward:
				{
					const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(Instruction);
					Successors.Add(FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, InInstructionIndex, Op.InstructionIndex));
					break;
				}
				case ERigVMOpCode::JumpAbsoluteIf:
				case ERigVMOpCode::JumpForwardIf:
				case ERigVMOpCode::JumpBackwardIf:
				{
					const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instruction);
					Successors.Add(FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, InInstructionIndex, Op.InstructionIndex));
					Successors.Add(InInstructionIndex + 1);
					break;
				}
				case ERigVMOpCode::JumpToBranch:
				{
					// An op carrying INDEX_NONE reaches no branch, so the loop yields no successor for it.
					const FRigVMJumpToBranchOp& Op = ByteCode.GetOpAt<FRigVMJumpToBranchOp>(Instruction);
					for (int32 BranchIndex = Op.FirstBranchInfoIndex; BranchIndex >= 0 && BranchIndex < ByteCode.NumBranches(); BranchIndex++)
					{
						const FRigVMBranchInfo& Branch = ByteCode.GetBranch(BranchIndex);
						if (Branch.InstructionIndex != InInstructionIndex)
						{
							break;
						}
						Successors.Add(Branch.FirstInstruction);
					}
					break;
				}
				default:
					Successors.Add(InInstructionIndex + 1);
					break;
			}

			Successors.RemoveAll([&InRegion](const int32 InSuccessor) { return !InRegion.Contains(InSuccessor); });
			return Successors;
		}

		/** Walks into the callable invoked at this instruction and derives promises within it. */
		void WalkCallable(const FRigPromiseInstructionRegion& InRegion, const FRigPromiseSpawnChain& InChain, const int32 InInstructionIndex)
		{
			const FRigVMInvokeCallableOp& Op = ByteCode.GetOpAt<FRigVMInvokeCallableOp>(Instructions[InInstructionIndex]);
			const FRigVMCallableInfo* const Callable = ByteCode.GetCallable(Op.CallableIndex);
			if (!Callable || EnteredCallableIndices.Contains(Callable->Index))
			{
				return;
			}

			// Contains is the only filter on a successor, so both ends bound what the walk may index.
			const FRigPromiseInstructionRegion CallableRegion{ Callable->FirstInstruction, Callable->LastInstruction };
			if (!Instructions.IsValidIndex(CallableRegion.FirstInstruction) ||
				!Instructions.IsValidIndex(CallableRegion.LastInstruction))
			{
				return;
			}

			EnteredCallableIndices.Push(Callable->Index);
			WalkRegion(CallableRegion, ExtendChain(InRegion, InChain, InInstructionIndex));
			EnteredCallableIndices.Pop();
		}

		/** Extends the spawn chain with call path, and whether it's conditional and repeatable at this instruction. */
		FRigPromiseSpawnChain ExtendChain(const FRigPromiseInstructionRegion& InRegion, const FRigPromiseSpawnChain& InChain, const int32 InInstructionIndex) const
		{
			FRigPromiseSpawnChain Chain;

			// A callable's callstack is relative to the callable, so the subjects compose as the walk descends
			Chain.CallSubjects = InChain.CallSubjects;
			if (const TArray<TWeakObjectPtr<UObject>>* const Callstack = ByteCode.GetCallstackForInstruction(InInstructionIndex))
			{
				Chain.CallSubjects.Append(*Callstack);
			}

			Chain.CallPathInstructions = InChain.CallPathInstructions;
			Chain.CallPathInstructions.Add(InInstructionIndex);

			Chain.bRepeatable = InChain.bRepeatable || IsInsideLoop(InRegion, InInstructionIndex);

			// The caller's arms first, then this instruction's, so the array stays outermost-first across
			// a descent into a callable.
			Chain.BranchBlocks = InChain.BranchBlocks;
			for (const FRigPromiseBranchBlock& Block : FindBranchBlocks(InInstructionIndex))
			{
				Chain.BranchBlocks.AddUnique(Block);
			}

			Chain.bConditional = !Chain.BranchBlocks.IsEmpty();

			return Chain;
		}

		/** Returns true if a sliced block encloses the instruction. */
		bool IsInsideLoop(const FRigPromiseInstructionRegion& InRegion, const int32 InInstructionIndex) const
		{
			// Count BeginBlock against EndBlock, so an open block marks the instruction as repeating.
			// The compiler brackets a control flow block only when the block is sliced, and only a loop slices.
			int32 OpenBlockDepth = 0;

			for (int32 InstructionIndex = InRegion.FirstInstruction; InstructionIndex < InInstructionIndex; InstructionIndex++)
			{
				const ERigVMOpCode OpCode = Instructions[InstructionIndex].OpCode;
				if (OpCode == ERigVMOpCode::BeginBlock)
				{
					OpenBlockDepth++;
				}
				else if (OpCode == ERigVMOpCode::EndBlock && OpenBlockDepth > 0)
				{
					OpenBlockDepth--;
				}
			}

			return OpenBlockDepth > 0;
		}

		/**
		 * Returns the branch arms enclosing the instruction, outermost first, empty where none do.
		 *
		 * A sliced block is skipped: a loop body is an iteration rather than an alternative.
		 */
		TArray<FRigPromiseBranchBlock> FindBranchBlocks(const int32 InInstructionIndex) const
		{
			TArray<FRigPromiseBranchBlock> Blocks;

			for (int32 BranchIndex = 0; BranchIndex < ByteCode.NumBranches(); BranchIndex++)
			{
				const FRigVMBranchInfo& BranchInfo = ByteCode.GetBranch(BranchIndex);

				// The completed label closes a control flow rather than opening an arm of it, so a spawn
				// inside it is not conditional on anything.
				const bool bSitsInOptionalBlock = BranchInfo.Label != FRigVMStruct::ControlFlowCompletedName &&
					InInstructionIndex >= BranchInfo.FirstInstruction &&
					InInstructionIndex <= BranchInfo.LastInstruction;

				if (!bSitsInOptionalBlock)
				{
					continue;
				}

				const URigVMNode* const ControlFlowNode = FindControlFlowNode(BranchInfo.InstructionIndex);

				// An If or a Select picks a value rather than gating a block, so it holds no control flow
				// blocks and resolves to nothing here. Its branch entries span the operand evaluation only
				// -- one to three instructions, sometimes zero-width -- which no spawn fits inside, so
				// dropping the arm cannot cost a spawn its conditionality.
				if (!ControlFlowNode)
				{
					continue;
				}

				// A loop's arms are iterations rather than alternatives, so an arm that runs many times or
				// none is not one a sibling can be merged against.
				if (ControlFlowNode->IsControlFlowBlockSliced(BranchInfo.Label))
				{
					continue;
				}

				Blocks.Emplace(
					BranchInfo.Label, BranchInfo.InstructionIndex,
					BranchInfo.FirstInstruction, BranchInfo.LastInstruction);
			}

			// By start, widest first on a tie. Encloses is reflexive, so it cannot order a sort.
			Blocks.Sort([](const FRigPromiseBranchBlock& InLeft, const FRigPromiseBranchBlock& InRight)
			{
				if (InLeft.GetFirstInstruction() != InRight.GetFirstInstruction())
				{
					return InLeft.GetFirstInstruction() < InRight.GetFirstInstruction();
				}

				return InLeft.GetLastInstruction() > InRight.GetLastInstruction();
			});

			return Blocks;
		}

		const FRigVMByteCode& ByteCode;
		const FRigVMInstructionArray& Instructions;
		FRigPromiseByteCodeDerivationResult Result;
		TArray<int32> EnteredCallableIndices;

		/** The arms enclosing each promise, indexed alike with Result.Promises. Consumed by the merge. */
		TArray<TArray<FRigPromiseBranchBlock>> BranchBlocksPerPromise;

		/**
		 * Every branch arm the walk reached, whether or not anything spawns inside it.
		 *
		 * Coverage is judged against the arms that exist: an arm spawning nothing is what makes an element
		 * conditional.
		 */
		TArray<FRigPromiseBranchBlock> BranchBlocks;

		/** The control flow node each branch instruction belongs to, which a merged promise is keyed from. */
		TMap<int32, FSoftObjectPath> BranchNodes;
	};

	/**
	 * What two spawns must agree on to be alternatives for one element.
	 *
	 * Everything the contract states, not merely the label: merging spawns that disagree would report
	 * a guarantee neither makes.
	 */
	struct FRigPromiseContract
	{
		FName Label;
		ERigElementType ElementType = ERigElementType::None;
		TOptional<ERigControlType> ControlType;
		int32 MinCount = 0;
		TOptional<int32> MaxCount;

		explicit FRigPromiseContract(const FRigPromise& InPromise)
			: Label(InPromise.Label)
			, ElementType(InPromise.ElementType)
			, ControlType(InPromise.ControlType)
			, MinCount(InPromise.MinCount)
			, MaxCount(InPromise.MaxCount)
		{
		}

		bool operator==(const FRigPromiseContract& InOther) const
		{
			return Label == InOther.Label &&
				ElementType == InOther.ElementType &&
				ControlType == InOther.ControlType &&
				MinCount == InOther.MinCount &&
				MaxCount == InOther.MaxCount;
		}

		friend uint32 GetTypeHash(const FRigPromiseContract& InContract)
		{
			const uint32 CountHash = HashCombine(
				GetTypeHash(InContract.MinCount),
				InContract.MaxCount.IsSet() ? GetTypeHash(InContract.MaxCount.GetValue()) : 0u);

			return HashCombine(
				HashCombine(GetTypeHash(InContract.Label), GetTypeHash(InContract.ElementType)),
				HashCombine(
					InContract.ControlType.IsSet() ? GetTypeHash(InContract.ControlType.GetValue()) : 0u,
					CountHash));
		}
	};

	/**
	 * Merges the spawns under one label that cover every arm of a branch, innermost branch first.
	 *
	 * An element spawned in every arm is guaranteed even though each spawn is individually skippable, so
	 * the alternatives become one promise holding every site rather than several promises. A merged
	 * promise stands in the arm outside its own branch, so the next branch out merges it like any other
	 * spawn and nesting needs no whole-tree analysis.
	 *
	 * The arms are taken from the walk rather than read off the promises: an arm that spawns nothing
	 * carries no promise, and that arm is what keeps a sibling's spawn conditional.
	 */
	static void MergeBranchAlternatives(
		TArray<FRigPromise>& InOutPromises,
		TArray<TArray<FRigPromiseBranchBlock>>& InOutArmsByPromise,
		TConstArrayView<FRigPromiseBranchBlock> InBranchBlocks,
		const TMap<int32, FSoftObjectPath>& InBranchNodes)
	{
		// Narrowest first, so a branch is merged only after every branch nested inside it. By width,
		// not position: sorting on FirstInstruction interleaves the nesting levels and merges an outer
		// branch before its inner ones.
		TArray<FRigPromiseBranchBlock> Arms(InBranchBlocks);
		Arms.Sort([](const FRigPromiseBranchBlock& InLeft, const FRigPromiseBranchBlock& InRight)
		{
			const int32 LeftWidth = InLeft.GetLastInstruction() - InLeft.GetFirstInstruction();
			const int32 RightWidth = InRight.GetLastInstruction() - InRight.GetFirstInstruction();

			if (LeftWidth != RightWidth)
			{
				return LeftWidth < RightWidth;
			}

			return InLeft.GetFirstInstruction() < InRight.GetFirstInstruction();
		});

		// The arms each promise still sits in, narrowing as each branch merges. Held beside the promises
		// rather than on them so nothing compile-local reaches the store.
		TArray<TArray<FRigPromiseBranchBlock>>& ArmsByPromise = InOutArmsByPromise;
		ArmsByPromise.SetNum(InOutPromises.Num());

		TSet<FRigPromiseBranchBlock> MergedArms;

		// Absorbed promises are marked rather than removed as each branch merges: the index sets below
		// address InOutPromises, and removing mid-walk would shift every index a later branch computed.
		TBitArray<> AbsorbedPromises(false, InOutPromises.Num());

		for (const FRigPromiseBranchBlock& Arm : Arms)
		{
			if (MergedArms.Contains(Arm))
			{
				continue;
			}

			TArray<FRigPromiseBranchBlock> BranchArms({ Arm });
			for (const FRigPromiseBranchBlock& Other : Arms)
			{
				if (Arm.SharesBranchWith(Other))
				{
					BranchArms.AddUnique(Other);
				}
			}

			// A one-armed control flow guarantees nothing, since the arm is still skippable.
			if (BranchArms.Num() < 2)
			{
				continue;
			}

			MergedArms.Append(BranchArms);

			// How many spawns each arm contributes, not merely which arms did: exactly one arm runs, so
			// an arm spawning the contract twice produces two elements and the merged range has to say
			// so.
			TMap<FRigPromiseContract, TArray<int32>> ByContract;
			TMap<FRigPromiseContract, TMap<FRigPromiseBranchBlock, int32>> ArmsCovered;

			for (int32 PromiseIndex = 0; PromiseIndex < InOutPromises.Num(); PromiseIndex++)
			{
				// An inner branch already folded this one into another promise, so it is no longer its
				// own contract and must not contribute to this branch's coverage.
				if (AbsorbedPromises[PromiseIndex])
				{
					continue;
				}

				const TArray<FRigPromiseBranchBlock>& PromiseArms = ArmsByPromise[PromiseIndex];

				const FRigPromiseBranchBlock* const InArm = PromiseArms.FindByPredicate(
					[&BranchArms](const FRigPromiseBranchBlock& InBlock)
					{
						return BranchArms.Contains(InBlock);
					});

				if (!InArm)
				{
					continue;
				}

				// A spawn inside a further branch does not cover this arm -- only that branch's own merge
				// speaks for it, and one happens only where every arm of it spawns.
				const bool bSitsDeeper = PromiseArms.ContainsByPredicate(
					[InArm](const FRigPromiseBranchBlock& InBlock)
					{
						return InBlock != *InArm && InArm->Encloses(InBlock);
					});

				if (bSitsDeeper)
				{
					continue;
				}

				const FRigPromiseContract Contract(InOutPromises[PromiseIndex]);

				ByContract.FindOrAdd(Contract).Add(PromiseIndex);
				ArmsCovered.FindOrAdd(Contract).FindOrAdd(*InArm)++;
			}

			for (const TPair<FRigPromiseContract, TArray<int32>>& Entry : ByContract)
			{
				const TMap<FRigPromiseBranchBlock, int32>* const Covered = ArmsCovered.Find(Entry.Key);
				if (!Covered || Covered->Num() < BranchArms.Num())
				{
					continue;
				}

				const int32 KeepIndex = Entry.Value[0];
				FRigPromise& Kept = InOutPromises[KeepIndex];

				// One arm runs, so the merged promise states the fewest and the most any single arm
				// produces -- not the total across arms, and not the first arm's count.
				int32 FewestFromOneArm = MAX_int32;
				int32 MostFromOneArm = 0;
				for (const TPair<FRigPromiseBranchBlock, int32>& ArmCount : *Covered)
				{
					FewestFromOneArm = FMath::Min(FewestFromOneArm, ArmCount.Value);
					MostFromOneArm = FMath::Max(MostFromOneArm, ArmCount.Value);
				}

				for (int32 EntryIndex = 1; EntryIndex < Entry.Value.Num(); EntryIndex++)
				{
					FRigPromise& Absorbed = InOutPromises[Entry.Value[EntryIndex]];

					Kept.SpawnSites.Append(MoveTemp(Absorbed.SpawnSites));
					Kept.bWithImportSkeletonNode |= Absorbed.bWithImportSkeletonNode;

					// The author wrote a description on one arm's spawn and not the other, so the merged
					// promise keeps whichever one exists rather than the first arm's blank.
					if (Kept.Description.IsEmpty())
					{
						Kept.Description = MoveTemp(Absorbed.Description);
					}

					AbsorbedPromises[Entry.Value[EntryIndex]] = true;
				}

				// Every contributor states the same per-spawn range, so an arm's output is its spawn
				// count times that range. An unset ceiling stays unset: unbounded times anything is
				// still unbounded.
				Kept.MinCount = Entry.Key.MinCount * FewestFromOneArm;
				Kept.MaxCount = Entry.Key.MaxCount.IsSet() ?
					TOptional<int32>(Entry.Key.MaxCount.GetValue() * MostFromOneArm) :
					TOptional<int32>();

				// Recorded rather than hashed here: identity is assigned once the store has been consulted,
				// which this derivation cannot reach.
				Kept.MergedBranchNode = InBranchNodes.FindChecked(Arm.GetBranchInstruction());

				ArmsByPromise[KeepIndex] = ArmsByPromise[KeepIndex].FilterByPredicate(
					[&BranchArms](const FRigPromiseBranchBlock& InBlock)
					{
						return !BranchArms.Contains(InBlock);
					});
			}
		}

		// Every level has merged, so an arm still recorded against a promise is one nothing covered --
		// the element is guaranteed only where none is left.
		for (int32 PromiseIndex = 0; PromiseIndex < InOutPromises.Num(); PromiseIndex++)
		{
			InOutPromises[PromiseIndex].bSpawnedOnEveryPath = ArmsByPromise[PromiseIndex].IsEmpty();
		}

		// Back to front, so an earlier removal cannot shift a later index.
		for (int32 PromiseIndex = InOutPromises.Num() - 1; PromiseIndex >= 0; PromiseIndex--)
		{
			if (AbsorbedPromises[PromiseIndex])
			{
				InOutPromises.RemoveAt(PromiseIndex);
				ArmsByPromise.RemoveAt(PromiseIndex);
			}
		}
	}

	void FRigPromiseByteCodeWalker::MergeWalkedAlternatives(TArray<FRigPromise>& InOutPromises)
	{
		MergeBranchAlternatives(InOutPromises, BranchBlocksPerPromise, BranchBlocks, BranchNodes);
	}
}

namespace UE::ControlRigEditor::Promises
{
	FRigPromiseByteCodeDerivation::FRigPromiseByteCodeDerivation(const FRigVMByteCode& InByteCode)
		: ByteCode(InByteCode)
	{
	}

	FRigPromiseByteCodeDerivationResult FRigPromiseByteCodeDerivation::Compute() const
	{
		using namespace UE::ControlRigEditor::Promises::Private;

		const FRigVMInstructionArray Instructions = ByteCode.GetInstructions();
		FRigPromiseByteCodeWalker Walker(ByteCode, Instructions);

		FRigPromiseByteCodeDerivationResult Result = Walker.WalkEntries(CollectConstructionEntryInstructions());

		// The arms index this byte code, so merging here keeps them from outliving the call that read it.
		Walker.MergeWalkedAlternatives(Result.Promises);

		return Result;
	}

	TArray<int32> FRigPromiseByteCodeDerivation::CollectConstructionEntryInstructions() const
	{
		TArray<int32> EntryInstructions;

		// Only these two events build a hierarchy, matching FControlRigExecuteContext::IsRunningAConstructionEvent
		for (const FName& ConstructionEventName : { FName(FRigUnit_PrepareForExecution::EventName), FName(FRigUnit_PostPrepareForExecution::EventName) })
		{
			const int32 EntryIndex = ByteCode.FindEntryIndex(ConstructionEventName);
			if (EntryIndex != INDEX_NONE)
			{
				EntryInstructions.Add(ByteCode.GetEntry(EntryIndex).InstructionIndex);
			}
		}

		return EntryInstructions;
	}
}
