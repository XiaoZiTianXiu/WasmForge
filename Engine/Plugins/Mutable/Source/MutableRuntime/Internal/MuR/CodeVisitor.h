// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/PlatformMath.h"
#include "HAL/UnrealMemory.h"
#include "Misc/AssertionMacros.h"
#include "MuR/Model.h"
#include "MuR/Operations.h"
#include "MuR/Parameters.h"
#include "MuR/Ptr.h"
#include "MuR/System.h"
#include "MuR/System.h"

namespace UE::Mutable::Private
{
    /** Code visitor that:
    * - is top-down
    * - cannot change the visited instructions.
    * - will not visit twice the same instruction with the same state.
    * - Its iterative
	*/
    template<typename STATE=int32>
    class UniqueConstCodeVisitorIterative
    {
    public:

        UniqueConstCodeVisitorIterative()
        {
            // Default state
            States.Add(STATE());
            CurrentState = 0;
        }

        //! Ensure virtual destruction
        virtual ~UniqueConstCodeVisitorIterative() = default;

    protected:

        //!
        void SetDefaultState(const STATE& State)
        {
            States[0] = State;
        }

        //!
        const STATE& GetDefaultState() const
        {
            return States[0];
        }

        //! Use this from visit to access the state at the time of processing the current
        //! instruction.
        STATE GetCurrentState() const
        {
            return States[CurrentState];
        }

        //! For manual recursion that changes the state for a specific path.
        void RecurseWithState(FOperation::ADDRESS Address, const STATE& NewState)
        {
			int32 StateIndex = States.Find(NewState);
            if (StateIndex==INDEX_NONE)
            {
				StateIndex = States.Add(NewState);
            }
            Pending.Emplace( Address, StateIndex );
        }

        //! For manual recursion that doesn't change the state for a specific path.
        void RecurseWithCurrentState(FOperation::ADDRESS Address)
        {
            Pending.Emplace( Address, CurrentState );
        }

        //! Index of the state of the instruction being visited, see RecurseWithStateIndex.
        int32 GetCurrentStateIndex() const
        {
            return CurrentState;
        }

        //! For manual recursion of a path that was suspended, possibly outside of Visit.
        void RecurseWithStateIndex(FOperation::ADDRESS Address, int32 StateIndex)
        {
            Pending.Emplace( Address, StateIndex );
        }

        //! Can be called from visit to set the state to visit all children ops
        void SetCurrentState(const STATE& NewState)
        {
			CurrentState = States.Find(NewState);
            if (CurrentState ==INDEX_NONE)
            {
				CurrentState = States.Add(NewState);
            }
        }


        //! Starts a new traversal from Root, nothing is visited until ContinueTraverse.
        void BeginTraverse(FOperation::ADDRESS Root, const FProgram& Program)
        {
            Visited.Empty(Program.NumOps);

            Pending.Reset();
            Pending.Reserve(Program.NumOps);
            Pending.Emplace(Root, 0);
        }

        //! Process all the pending operations and visit all children if necessary. Operations added afterwards with
        //! RecurseWithStateIndex are visited by the next call, operations already visited are not visited again.
        void ContinueTraverse(const FProgram& Program)
        {
            while ( Pending.Num() )
            {
                FOperation::ADDRESS Address = Pending.Last().Address;
                CurrentState = Pending.Last().StateIndex;
                Pending.Pop();

                bool bRecurse = false;

                bool bVisitedInThisState = Visited.FindOrAdd(Address).Contains(CurrentState);
                if (!bVisitedInThisState)
                {
                    Visited[Address].Add(CurrentState);

                    // Visit may change current state
                    bRecurse = Visit(Address, Program);
                }

                if (bRecurse)
                {
                    ForEachReference( Program, Address, [this](FOperation::ADDRESS Ref)
                    {
                        if (Ref)
                        {
                            Pending.Emplace(Ref, CurrentState);
                        }
                    });
                }
            }
        }


    private:

        /** Do the actual work by overriding this in the derived classes.
         * Return true if the traverse has to continue with the children of the given address.
		 */
        virtual bool Visit(FOperation::ADDRESS, const FProgram&) = 0;

        //! Operations to be processed
        struct FPending
        {
			FPending()
			{
				Address = 0;
				StateIndex = 0;
			}

			FPending(FOperation::ADDRESS InAddress, int32 InStateIndex)
			{
				Address = InAddress;
				StateIndex = InStateIndex;
			}
			
			FOperation::ADDRESS Address=0;
            int32 StateIndex=0;
        };
		TArray<FPending> Pending;

        //! States found so far
		TArray<STATE> States;

        //! Index of the current state, from the States array.
        int32 CurrentState;
    	
        //! Array of states visited for each operation.
        //! Empty array means operation not visited at all.
		TMap<FOperation::ADDRESS, TArray<int32>> Visited;
    };


    //---------------------------------------------------------------------------------------------
    //! Code visitor template for visitors that:
    //! - only traverses the operations that are relevant for a given set of parameter values. It
    //! only considers the discrete parameters like integers and booleans. In the case of forks
    //! caused by continuous parameters like float weights for interpolation, all the branches are
    //! traversed.
    //! - cannot change the instructinos
    //---------------------------------------------------------------------------------------------
    struct COVERED_CODE_VISITOR_STATE
    {
    };

    template<typename PARENT,typename STATE>
    class DiscreteCoveredCodeVisitorBase : public PARENT
    {
    public:

        DiscreteCoveredCodeVisitorBase(const TSharedRef<FLiveInstance>& InLiveInstance) : LiveInstance(InLiveInstance)
        {
            Model = InLiveInstance->Model;

            // Visiting state
            PARENT::SetDefaultState( STATE() );
        }

        /** Starts a traversal from At, nothing is visited until Continue. */
        void Begin( FOperation::ADDRESS At )
        {
            PARENT::SetDefaultState( STATE() );

            BlockedOps.Reset();
            SelectorValues.Reset();

            PARENT::BeginTraverse( At, Model->GetProgram() );
        }

        /**
         * Visits until every pending path waits for the value of a selector: the condition of a conditional or the
         * variable of a switch.
         * @return The selectors to evaluate before calling SetSelectorValue for each of them and Continue again. Empty
         * once the traversal is complete.
         */
        TArray<FOperation::ADDRESS> Continue()
        {
            PARENT::ContinueTraverse( Model->GetProgram() );

            TArray<FOperation::ADDRESS> Selectors;
            BlockedOps.GenerateKeyArray(Selectors);

            return Selectors;
        }

        /** Resumes the paths waiting for Selector. Conditions take 0 or 1. */
        void SetSelectorValue( FOperation::ADDRESS Selector, int32 Value )
        {
            SelectorValues.Add(Selector, Value);

            TArray<FSelectorOp, TInlineAllocator<1>> Waiting;
            if (BlockedOps.RemoveAndCopyValue(Selector, Waiting))
            {
                for (const FSelectorOp& Op : Waiting)
                {
                    PARENT::RecurseWithStateIndex(SelectBranch(Op, Value), Op.StateIndex);
                }
            }
        }

    protected:

        virtual bool Visit(FOperation::ADDRESS Address, const FProgram& Program)
        {
            bool bRecurse = true;

            EOpType Type = Program.GetOpType(Address);

            switch ( Type )
            {
            case EOpType::NU_CONDITIONAL:
            case EOpType::SC_CONDITIONAL:
            case EOpType::CO_CONDITIONAL:
            case EOpType::IM_CONDITIONAL:
            case EOpType::ME_CONDITIONAL:
            case EOpType::LA_CONDITIONAL:
            case EOpType::IN_CONDITIONAL:
            case EOpType::ED_CONDITIONAL:
            case EOpType::MI_CONDITIONAL:
            case EOpType::SK_CONDITIONAL:
            case EOpType::AC_CONDITIONAL:
            case EOpType::LD_CONDITIONAL:
            case EOpType::MA_CONDITIONAL:
            case EOpType::PR_CONDITIONAL:
            case EOpType::IS_CONDITIONAL:
            case EOpType::PE_CONDITIONAL:
            case EOpType::HO_CONDITIONAL:
            	{
            		FOperation::ConditionalArgs Args = Program.GetOpArgs<FOperation::ConditionalArgs>(Address);

            		bRecurse = false;

            		PARENT::RecurseWithCurrentState( Args.condition );

            		// If there is no expression, we'll assume true.
            		if (Args.condition)
            		{
            			FollowSelectedBranch({ Address, PARENT::GetCurrentStateIndex(), false }, Args.condition);
            		}
            		else
            		{
            			PARENT::RecurseWithCurrentState( Args.yes );
            		}
            		break;
            	}

            case EOpType::NU_SWITCH:
            case EOpType::SC_SWITCH:
            case EOpType::CO_SWITCH:
            case EOpType::IM_SWITCH:
            case EOpType::ME_SWITCH:
            case EOpType::LA_SWITCH:
            case EOpType::IN_SWITCH:
            case EOpType::ED_SWITCH:
            case EOpType::SK_SWITCH:
            case EOpType::AC_SWITCH:
            case EOpType::LD_SWITCH:
            case EOpType::MI_SWITCH:
            case EOpType::MA_SWITCH:
            case EOpType::PR_SWITCH:
            case EOpType::HO_SWITCH:
            	{
            		bRecurse = false;

            		FOperation::ADDRESS VarAddress;
            		FMemory::Memcpy(&VarAddress, Program.GetOpArgsPointer(Address), sizeof(FOperation::ADDRESS));

            		if (VarAddress)
            		{
            			PARENT::RecurseWithCurrentState( VarAddress );

            			FollowSelectedBranch({ Address, PARENT::GetCurrentStateIndex(), true }, VarAddress);
            		}

            		break;
            	}
            }

            return bRecurse;
        }

		TSharedPtr<const FModel> Model;
    	TSharedRef<FLiveInstance> LiveInstance;

    private:

        /** A conditional or switch operation whose branch depends on the value of a selector. */
        struct FSelectorOp
        {
            FOperation::ADDRESS At = 0;
            int32 StateIndex = 0;
            bool bIsSwitch = false;
        };

        /** Ops waiting for the value of each selector. */
        TMap<FOperation::ADDRESS, TArray<FSelectorOp, TInlineAllocator<1>>> BlockedOps;

        /** Values of the selectors evaluated so far in this traversal. */
        TMap<FOperation::ADDRESS, int32> SelectorValues;

        /** Follows the branch of Op if the value of its selector is known, otherwise the path waits for it. */
        void FollowSelectedBranch(const FSelectorOp& Op, FOperation::ADDRESS Selector)
        {
            if (const int32* Value = SelectorValues.Find(Selector))
            {
                PARENT::RecurseWithStateIndex(SelectBranch(Op, *Value), Op.StateIndex);
            }
            else
            {
                BlockedOps.FindOrAdd(Selector).Add(Op);
            }
        }

        /** Address of the branch Op takes when its selector has the given value. */
        FOperation::ADDRESS SelectBranch(const FSelectorOp& Op, int32 Var) const
        {
            const FProgram& Program = Model->GetProgram();

            if (!Op.bIsSwitch)
            {
                FOperation::ConditionalArgs Args = Program.GetOpArgs<FOperation::ConditionalArgs>(Op.At);
                return Var ? Args.yes : Args.no;
            }

            const uint8* Data = Program.GetOpArgsPointer(Op.At);

            // Skip the variable, already known.
            Data += sizeof(FOperation::ADDRESS);

            FOperation::ADDRESS DefAddress;
            FMemory::Memcpy(&DefAddress, Data, sizeof(FOperation::ADDRESS));
            Data += sizeof(FOperation::ADDRESS);

            FOperation::FSwitchCaseDescriptor CaseDesc;
            FMemory::Memcpy(&CaseDesc, Data, sizeof(FOperation::FSwitchCaseDescriptor));
            Data += sizeof(FOperation::FSwitchCaseDescriptor);

            if (!CaseDesc.bUseRanges)
            {
            	for (uint32 CaseIndex = 0; CaseIndex < CaseDesc.Count; ++CaseIndex)
            	{
            		int32 Condition;
            		FMemory::Memcpy(&Condition, Data, sizeof(int32));
            		Data += sizeof(int32);

            		FOperation::ADDRESS CaseAt;
            		FMemory::Memcpy(&CaseAt, Data, sizeof(FOperation::ADDRESS));
            		Data += sizeof(FOperation::ADDRESS);

            		if (CaseAt && Var == (int32)Condition)
            		{
            			return CaseAt;
            		}
            	}
            }
            else
            {
            	for (uint32 C = 0; C < CaseDesc.Count; ++C)
            	{
            		int32 ConditionStart;
            		FMemory::Memcpy(&ConditionStart, Data, sizeof(int32));
            		Data += sizeof(int32);

            		uint32 RangeSize;
            		FMemory::Memcpy(&RangeSize, Data, sizeof(uint32));
            		Data += sizeof(uint32);

            		FOperation::ADDRESS CaseAt;
            		FMemory::Memcpy(&CaseAt, Data, sizeof(FOperation::ADDRESS));
            		Data += sizeof(FOperation::ADDRESS);

            		if (CaseAt && Var >= ConditionStart && Var < int32(ConditionStart + RangeSize))
            		{
            			return CaseAt;
            		}
            	}
            }

            return DefAddress;
        }
    };


    /** Code visitor that :
    * - only traverses the operations that are relevant for a given set of parameter values. It
    * only considers the discrete parameters like integers and booleans. In the case of forks
    * caused by continuous parameters like float weights for interpolation, all the branches are
    * traversed.
    * - cannot change the instructions
    * - will not repeat visits to instructions with the same state
    * - the state has to be a compatible with COVERED_CODE_VISITOR_STATE
    */
    template<typename COVERED_STATE = COVERED_CODE_VISITOR_STATE>
    class UniqueDiscreteCoveredCodeVisitor : public DiscreteCoveredCodeVisitorBase<UniqueConstCodeVisitorIterative<COVERED_STATE>, COVERED_STATE>
    {
        using PARENT=DiscreteCoveredCodeVisitorBase<UniqueConstCodeVisitorIterative<COVERED_STATE>, COVERED_STATE>;

    public:

        UniqueDiscreteCoveredCodeVisitor(const TSharedRef<FLiveInstance>& InLiveInstance)
            : PARENT(InLiveInstance)
        {
        }

    };

}

