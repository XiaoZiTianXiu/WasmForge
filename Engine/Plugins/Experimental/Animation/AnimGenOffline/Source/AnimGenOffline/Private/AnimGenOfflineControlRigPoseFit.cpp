// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineControlRigPoseFit.h"

#include "AnimGenOfflineLog.h"
#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "ControlRig.h"
#include "Rigs/RigHierarchy.h"
#include "UObject/Class.h"
#include "Units/Execution/RigUnit_InverseExecution.h"

namespace UE::AnimGenOffline
{
	namespace
	{
		// A rotation error counts as the distance it moves a point this far from the joint, in centimeters.
		constexpr double RotationLeverLength = 10.0;

		// The smallest bone error in centimeters a fit tries to remove.
		constexpr double MinimumTolerance = 0.01;

		// A discrete control such as an FK and IK switch is keyed for animators, so it only changes for a visible gain in centimeters.
		constexpr double ModeGain = 0.1;

		constexpr int32 MaxModePasses = 4;
		constexpr int32 MaxCorrectionPasses = 4;

		// The most forward solves one evaluation runs while the pose has not settled.
		constexpr int32 MaxSettleSolves = 3;

		// A fit starts no further trial once it ran this many forward solves, which bounds the time of a first import into a rig.
		constexpr int32 MaxFitForwardSolves = 4000;

		// The probe turns and shifts a control in its own space, oblique so every rigid follower moves.
		constexpr double ProbeAngle = 0.1;
		const FVector ProbeAxis = FVector(1.0, 2.0, 3.0).GetSafeNormal();
		const FVector ProbeOffset(1.0, 0.6, 1.4);

		struct FFitScore
		{
			double SquaredError = 0.0;
			double MaxError = 0.0;
		};

		struct FResolvedFollower
		{
			int32 ControlIndex = INDEX_NONE;
			int32 FitBoneIndex = INDEX_NONE;
			int32 FollowerIndex = INDEX_NONE;
			double Floor = 0.0;
			bool bRotationOnly = false;
		};

		bool IsFittableControl(const FControlSettingsTopology& Settings)
		{
			return !Settings.bIsTransientControl && (Settings.AnimationType == ERigControlAnimationType::AnimationControl ||
				Settings.AnimationType == ERigControlAnimationType::AnimationChannel);
		}

		bool IsModeControl(const FControlSettingsTopology& Settings)
		{
			return IsFittableControl(Settings) && (Settings.ControlType == ERigControlType::Bool ||
				(Settings.ControlType == ERigControlType::Integer && Settings.ControlEnum != nullptr));
		}

		// Compares two values of a discrete control, a bool or an integer with an enum.
		bool IsSameModeValue(const FControlSettingsTopology& Settings, const FRigControlValue& First, const FRigControlValue& Second)
		{
			if (Settings.ControlType == ERigControlType::Bool)
			{
				return First.Get<bool>() == Second.Get<bool>();
			}
			return First.Get<int32>() == Second.Get<int32>();
		}

		bool IsTransformControl(const FControlSettingsTopology& Settings)
		{
			if (!IsFittableControl(Settings) || Settings.AnimationType != ERigControlAnimationType::AnimationControl)
			{
				return false;
			}
			switch (Settings.ControlType)
			{
			case ERigControlType::Position:
			case ERigControlType::Rotator:
			case ERigControlType::Transform:
			case ERigControlType::TransformNoScale:
			case ERigControlType::EulerTransform:
				return true;
			default:
				return false;
			}
		}

		class FPoseFitter
		{
		public:
			FPoseFitter(UControlRig& InControlRig, URigHierarchy& InHierarchy, TConstArrayView<FControlRigPoseFitBone> InBones)
				: ControlRig(InControlRig)
				, Hierarchy(InHierarchy)
				, Bones(InBones)
				, Controls(InHierarchy.GetControlElements())
			{
				// Control values store single precision, so a pose far from the origin cannot land closer than its precision.
				double MaxTranslation = 0.0;
				for (const FControlRigPoseFitBone& Bone : Bones)
				{
					MaxTranslation = FMath::Max(MaxTranslation, Bone.GlobalTransform.GetTranslation().GetAbsMax());
				}
				Tolerance = MinimumTolerance + 8.0 * FLT_EPSILON * MaxTranslation;
				Context.SetKey = EControlRigSetKey::Never;
				SettleBones.SetNum(Bones.Num());
			}

			FControlRigPoseFitResult Run(FControlRigPoseFit& Fit)
			{
				// The values the rig comes with, such as the ones Sequencer evaluates, which every control the fit does not choose keeps.
				TArray<FRigControlValue> StartValues;
				ReadControls(StartValues);
				if (Fit.bHasModes)
				{
					ApplyModes(Fit.Modes);
				}

				// The residual, the followers and their floors were measured under one value of every discrete control and hold
				// for that state alone. Under any other state the modes are searched and the followers probed again.
				const bool bKnownState = Fit.bHasModes && HoldsDiscreteState(Fit.DiscreteState);
				if (!bKnownState)
				{
					Fit.Followers.Reset();
					Fit.bFollowersProbed = false;
				}
				FFitScore Best = SolveBackwardAndForward();
				TArray<FRigControlValue> BestValues;
				CaptureControls(BestValues);
				if (Best.MaxError > Tolerance && bKnownState)
				{
					// Followers left unprobed, as by a search cut short by its budget, are probed under the cached modes and their floors recorded.
					const bool bUseFloors = Fit.bFollowersProbed;
					if (!Fit.bFollowersProbed)
					{
						ProbeFollowers(Fit.Followers);
						Fit.bFollowersProbed = true;
						Best = HoldBest(Best, BestValues);
					}
					ResolveFollowers(Fit.Followers, bUseFloors);
					Best = CorrectControls(Best, BestValues);
					if (!bUseFloors && !IsOverBudget())
					{
						RecordFollowerFloors(Fit.Followers);
					}
				}
				if (!bKnownState || (Best.MaxError > Tolerance && Best.MaxError > Fit.Residual + Tolerance))
				{
					SearchModes(Best, BestValues, Fit);
					if (Best.MaxError > Tolerance && !IsOverBudget())
					{
						Best = HoldBest(Best, BestValues);
						if (!Fit.bFollowersProbed)
						{
							ProbeFollowers(Fit.Followers);
							Fit.bFollowersProbed = true;
							Best = HoldBest(Best, BestValues);
						}
						ResolveFollowers(Fit.Followers, false);
						Best = CorrectControls(Best, BestValues);
					}
					Best = HoldBest(Best, BestValues);
					RecordModes(BestValues, StartValues, Fit.Modes);
					RecordDiscreteState(BestValues, Fit.DiscreteState);

					// A search that keeps its modes shows them to be the best for a harder pose too, so their residual only grows.
					Fit.Residual = bKnownState && !bModesChanged ? FMath::Max(Fit.Residual, Best.MaxError) : Best.MaxError;
					Fit.bHasModes = true;
					if (IsOverBudget())
					{
						// A search cut short keeps its modes, so later imports do not pay for it again, but proves no floors.
						Fit.Followers.Reset();
						Fit.bFollowersProbed = false;
					}
					else
					{
						RecordFollowerFloors(Fit.Followers);
					}
				}
				Best = HoldBest(Best, BestValues);
				SyncPreferredAngles();
				Result.MaxError = Best.MaxError;
				return Result;
			}

		private:
			bool IsOverBudget() const
			{
				return Result.NumForwardSolves >= MaxFitForwardSolves;
			}

			// A pose within tolerance needs no mode search. Beyond that a trial has to lower the squared error by the squared mode
			// gain, so once less than that is left no trial can be kept, however many bones still carry a small error.
			bool CanModeImprove(const FFitScore& Best) const
			{
				return Best.MaxError > Tolerance && Best.SquaredError > FMath::Square(FMath::Max(ModeGain, Tolerance));
			}

			// A trial counts when it lowers the squared error by more than one bone moving by the tolerance. The gain is absolute,
			// because bones the rig drives procedurally add error no trial can remove.
			bool IsImprovement(const FFitScore& Candidate, const FFitScore& Reference, double Gain = 0.0) const
			{
				return Candidate.SquaredError < Reference.SquaredError - FMath::Square(FMath::Max(Gain, Tolerance));
			}

			void SetTargetBones()
			{
				for (const FControlRigPoseFitBone& Bone : Bones)
				{
					Hierarchy.SetLocalTransform(Bone.RigBoneIndex, Bone.LocalTransform, true);
				}
			}

			/**
			 * Solves the current control values forward until the bones settle, and measures the settled pose.
			 * Each solve starts from the initial bone pose, which is the input Sequencer gives the rig, since a rig can leave a
			 * bone on its input or blend with it. A forward solve can also rewrite controls, such as IK controls aligned to FK,
			 * and the rig keeps solving every frame from the values its last solve left. So the pose an animator sees is the one
			 * repeated solves settle on, and SolvedInputs holds the control values of that settled state.
			 */
			FFitScore SolveForward()
			{
				for (int32 SolveIndex = 0; SolveIndex < MaxSettleSolves; ++SolveIndex)
				{
					ReadControls(SolvedInputs);
					Hierarchy.ResetPoseToInitial(ERigElementType::Bone);

					// The whole event queue runs, as it does for the mesh, since a rig can pose bones and controls after its forward solve.
					ControlRig.Evaluate_AnyThread();
					++Result.NumForwardSolves;
					bool bSettled = SolveIndex > 0;
					for (int32 FitBoneIndex = 0; FitBoneIndex < Bones.Num(); ++FitBoneIndex)
					{
						const FTransform Solved = Hierarchy.GetGlobalTransform(Bones[FitBoneIndex].RigBoneIndex);
						bSettled = bSettled && Solved.Equals(SettleBones[FitBoneIndex], 0.5 * Tolerance);
						SettleBones[FitBoneIndex] = Solved;
					}
					if (bSettled)
					{
						break;
					}
				}
				return Measure();
			}

			FFitScore SolveBackwardAndForward()
			{
				SetTargetBones();
				ControlRig.Execute(FRigUnit_InverseExecution::EventName);
				++Result.NumBackwardSolves;
				return SolveForward();
			}

			// Returns the position error and the rotation error of one bone, the rotation scaled by its lever.
			void GetBoneErrors(int32 FitBoneIndex, double& OutPositionError, double& OutRotationError) const
			{
				const FControlRigPoseFitBone& Bone = Bones[FitBoneIndex];
				if (!Bone.bMeasured)
				{
					OutPositionError = 0.0;
					OutRotationError = 0.0;
					return;
				}
				const FTransform Current = Hierarchy.GetGlobalTransform(Bone.RigBoneIndex);
				OutPositionError = FVector::Dist(Current.GetTranslation(), Bone.GlobalTransform.GetTranslation());
				OutRotationError = Current.GetRotation().AngularDistance(Bone.GlobalTransform.GetRotation()) * RotationLeverLength;
			}

			double GetBoneError(int32 FitBoneIndex) const
			{
				double PositionError = 0.0;
				double RotationError = 0.0;
				GetBoneErrors(FitBoneIndex, PositionError, RotationError);
				return FMath::Max(PositionError, RotationError);
			}

			FFitScore Measure() const
			{
				FFitScore Score;
				for (int32 FitBoneIndex = 0; FitBoneIndex < Bones.Num(); ++FitBoneIndex)
				{
					double PositionError = 0.0;
					double RotationError = 0.0;
					GetBoneErrors(FitBoneIndex, PositionError, RotationError);
					Score.SquaredError += FMath::Square(PositionError) + FMath::Square(RotationError);
					Score.MaxError = FMath::Max(Score.MaxError, FMath::Max(PositionError, RotationError));
				}
				return Score;
			}

			void ReadControls(TArray<FRigControlValue>& OutValues) const
			{
				OutValues.SetNum(Controls.Num());
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num(); ++ControlIndex)
				{
					FRigControlElement* Control = Controls[ControlIndex];
					if (Control == nullptr)
					{
						continue;
					}
					// Preferred Euler angles lag behind a control moved by its global transform, so the value comes from the transform.
					OutValues[ControlIndex] = Hierarchy.GetControlValue(Control, ERigControlValueType::Current, false);
				}
			}

			// Records the control values the last forward solve started from, which becomes the best pose so far. A forward
			// solve may write controls itself, so only its inputs reproduce the pose it solved.
			void CaptureControls(TArray<FRigControlValue>& OutValues)
			{
				OutValues = SolvedInputs;
				bHoldsBest = true;
			}

			// Writes a value and moves the preferred Euler angles along with it, nearest to their winding, since Sequencer keys
			// rotations from those angles.
			void SetValue(FRigControlElement& Control, const FRigControlValue& Value)
			{
				Hierarchy.SetControlValue(&Control, Value, ERigControlValueType::Current, false, false, false, true);
			}

			// Moves the preferred Euler angles of every rotation control onto the rotation it holds, keeping their winding.
			void SyncPreferredAngles()
			{
				for (FRigControlElement* Control : Controls)
				{
					if (Control == nullptr)
					{
						continue;
					}
					const ERigControlType ControlType = Hierarchy.GetControlSettingsTopology(Control).ControlType;
					if (ControlType == ERigControlType::Rotator || ControlType == ERigControlType::EulerTransform)
					{
						SetValue(*Control, Hierarchy.GetControlValue(Control, ERigControlValueType::Current, false));
					}
				}
			}

			void RestoreControls(TConstArrayView<FRigControlValue> Values)
			{
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num() && ControlIndex < Values.Num(); ++ControlIndex)
				{
					FRigControlElement* Control = Controls[ControlIndex];
					if (Control == nullptr)
					{
						continue;
					}
					SetValue(*Control, Values[ControlIndex]);
				}
			}

			// Puts the best control values back on the rig and solves them, unless the rig holds them, and returns what it solved.
			FFitScore HoldBest(const FFitScore& Best, TConstArrayView<FRigControlValue> BestValues)
			{
				if (bHoldsBest)
				{
					return Best;
				}
				RestoreControls(BestValues);
				const FFitScore Restored = SolveForward();
				bHoldsBest = true;
				if (Restored.MaxError > Best.MaxError + Tolerance)
				{
					UE_LOGF(LogAnimGenOffline, Verbose, "Control Rig '%ls' solved its best control values to %.4f cm instead of %.4f cm.",
						*ControlRig.GetName(), Restored.MaxError, Best.MaxError);
				}
				return Restored;
			}

			int32 FindControlIndex(FName ControlName) const
			{
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num(); ++ControlIndex)
				{
					const FRigControlElement* Control = Controls[ControlIndex];
					if (Control != nullptr && Control->GetFName() == ControlName)
					{
						return ControlIndex;
					}
				}
				return INDEX_NONE;
			}

			void ApplyModes(TConstArrayView<FControlRigPoseFitMode> Modes)
			{
				for (const FControlRigPoseFitMode& Mode : Modes)
				{
					const int32 ControlIndex = FindControlIndex(Mode.ControlName);
					if (ControlIndex == INDEX_NONE)
					{
						continue;
					}
					FRigControlElement* Control = Controls[ControlIndex];
					if (Control == nullptr || !IsModeControl(Hierarchy.GetControlSettingsTopology(Control)))
					{
						continue;
					}
					SetValue(*Control, Mode.Value);
				}
			}

			// Whether every discrete control of the rig holds the value DiscreteState lists for it, and DiscreteState lists no other control.
			bool HoldsDiscreteState(TConstArrayView<FControlRigPoseFitMode> DiscreteState) const
			{
				int32 NumMatchedControls = 0;
				for (FRigControlElement* Control : Controls)
				{
					if (Control == nullptr)
					{
						continue;
					}
					const FControlSettingsTopology& Settings = Hierarchy.GetControlSettingsTopology(Control);
					if (!IsModeControl(Settings))
					{
						continue;
					}
					const FName ControlName = Control->GetFName();
					const FControlRigPoseFitMode* State = DiscreteState.FindByPredicate([ControlName](const FControlRigPoseFitMode& Candidate)
					{
						return Candidate.ControlName == ControlName;
					});
					if (State == nullptr || !IsSameModeValue(Settings, State->Value, Hierarchy.GetControlValue(Control, ERigControlValueType::Current, false)))
					{
						return false;
					}
					++NumMatchedControls;
				}
				return NumMatchedControls == DiscreteState.Num();
			}

			// Stores the value of every discrete control in the best pose, the state the residual and the floors are measured under.
			void RecordDiscreteState(TConstArrayView<FRigControlValue> BestValues, TArray<FControlRigPoseFitMode>& OutDiscreteState) const
			{
				OutDiscreteState.Reset();
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num() && ControlIndex < BestValues.Num(); ++ControlIndex)
				{
					const FRigControlElement* Control = Controls[ControlIndex];
					if (Control != nullptr && IsModeControl(Hierarchy.GetControlSettingsTopology(Control)))
					{
						OutDiscreteState.Add({Control->GetFName(), BestValues[ControlIndex]});
					}
				}
			}

			// Updates the modes earlier searches chose and adds each discrete control that left its start value. Every other discrete
			// control is not recorded, so later imports leave it on the value the rig comes with.
			void RecordModes(TConstArrayView<FRigControlValue> BestValues, TConstArrayView<FRigControlValue> StartValues,
				TArray<FControlRigPoseFitMode>& InOutModes) const
			{
				for (FControlRigPoseFitMode& Mode : InOutModes)
				{
					const int32 ControlIndex = FindControlIndex(Mode.ControlName);
					if (!BestValues.IsValidIndex(ControlIndex))
					{
						continue;
					}
					const FRigControlElement* Control = Controls[ControlIndex];
					if (Control != nullptr && IsModeControl(Hierarchy.GetControlSettingsTopology(Control)))
					{
						Mode.Value = BestValues[ControlIndex];
					}
				}
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num() && ControlIndex < BestValues.Num() && ControlIndex < StartValues.Num(); ++ControlIndex)
				{
					const FRigControlElement* Control = Controls[ControlIndex];
					if (Control == nullptr)
					{
						continue;
					}
					const FControlSettingsTopology& Settings = Hierarchy.GetControlSettingsTopology(Control);
					if (!IsModeControl(Settings) || IsSameModeValue(Settings, BestValues[ControlIndex], StartValues[ControlIndex]))
					{
						continue;
					}
					const FName ControlName = Control->GetFName();
					if (!InOutModes.ContainsByPredicate([ControlName](const FControlRigPoseFitMode& Mode) { return Mode.ControlName == ControlName; }))
					{
						InOutModes.Add({ControlName, BestValues[ControlIndex]});
					}
				}
			}

			// Lists the values a discrete control can take other than its current one.
			void GetAlternativeValues(const FRigControlElement& Control, const FRigControlValue& Current, TArray<FRigControlValue>& OutValues) const
			{
				OutValues.Reset();
				const FControlSettingsTopology& Settings = Hierarchy.GetControlSettingsTopology(&Control);
				if (Settings.ControlType == ERigControlType::Bool)
				{
					OutValues.Add(FRigControlValue::Make<bool>(!Current.Get<bool>()));
					return;
				}
				const UEnum* ControlEnum = Settings.ControlEnum;
				if (ControlEnum == nullptr)
				{
					return;
				}
				const int32 NumValues = ControlEnum->NumEnums() - (ControlEnum->ContainsExistingMax() ? 1 : 0);
				const int32 CurrentValue = Current.Get<int32>();
				for (int32 EnumIndex = 0; EnumIndex < NumValues; ++EnumIndex)
				{
					const int32 Value = static_cast<int32>(ControlEnum->GetValueByIndex(EnumIndex));
					if (Value != CurrentValue && !ControlEnum->HasMetaData(TEXT("Hidden"), EnumIndex))
					{
						OutValues.Add(FRigControlValue::Make<int32>(Value));
					}
				}
			}

			// Solves the best values with the given discrete controls changed, and keeps the result when it improves.
			bool TryModes(TConstArrayView<TPair<int32, const FRigControlValue*>> Changes, FFitScore& Best, TArray<FRigControlValue>& BestValues,
				double* OutSquaredErrorChange = nullptr)
			{
				RestoreControls(BestValues);
				for (const TPair<int32, const FRigControlValue*>& Change : Changes)
				{
					FRigControlElement* Control = Controls[Change.Key];
					if (Control != nullptr && Change.Value != nullptr)
					{
						SetValue(*Control, *Change.Value);
					}
				}
				const FFitScore Trial = SolveBackwardAndForward();
				bHoldsBest = false;
				if (OutSquaredErrorChange)
				{
					*OutSquaredErrorChange = Trial.SquaredError - Best.SquaredError;
				}
				if (!IsImprovement(Trial, Best, ModeGain))
				{
					return false;
				}
				Best = Trial;
				CaptureControls(BestValues);
				bModesChanged = true;
				return true;
			}

			// Solves the best values with one discrete control changed, then probes and corrects the transform controls under
			// that mode, so the mode is judged by the pose it can reach. Kept when that beats the corrected best.
			bool TryCorrectedMode(int32 ControlIndex, const FRigControlValue& Value, FFitScore& Best, TArray<FRigControlValue>& BestValues,
				FControlRigPoseFit& Fit)
			{
				FRigControlElement* Control = Controls[ControlIndex];
				if (Control == nullptr)
				{
					return false;
				}
				RestoreControls(BestValues);
				SetValue(*Control, Value);
				FFitScore Trial = SolveBackwardAndForward();
				TrialValues = SolvedInputs;

				// The rig holds the trial, which the probe and the correction treat as their best state.
				bHoldsBest = true;
				ProbeFollowers(TrialFollowers);
				ResolveFollowers(TrialFollowers, false);
				Trial = CorrectControls(Trial, TrialValues);
				if (!IsImprovement(Trial, Best, ModeGain))
				{
					bHoldsBest = false;
					return false;
				}
				Best = Trial;
				BestValues = TrialValues;
				Fit.Followers = TrialFollowers;
				Fit.bFollowersProbed = true;
				bModesChanged = true;
				return true;
			}

			/**
			 * Local search over the discrete controls. Each pass tries, in order of cost, until one step improves the error.
			 * 1. One control at a time, solved backward and forward.
			 * 2. The transform controls of the current modes are corrected. Then every control that changed the error on its own
			 *    is tried again with the transform controls corrected under it, since a backward solve can leave a mode such as
			 *    FK unposed although its controls can reach the pose.
			 * 3. Two controls at a time, one of which changed the error on its own, since FK can need its space switched too.
			 * Fit receives the followers whenever the search probed them for the modes it ends on.
			 */
			void SearchModes(FFitScore& Best, TArray<FRigControlValue>& BestValues, FControlRigPoseFit& Fit)
			{
				TArray<int32> ModeControls;
				ModeControls.Reserve(Controls.Num());
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num(); ++ControlIndex)
				{
					const FRigControlElement* Control = Controls[ControlIndex];
					if (Control != nullptr && IsModeControl(Hierarchy.GetControlSettingsTopology(Control)))
					{
						ModeControls.Add(ControlIndex);
					}
				}
				TArray<TArray<FRigControlValue>> Alternatives;
				Alternatives.SetNum(ModeControls.Num());
				TBitArray<> Influential(false, ModeControls.Num());
				for (int32 PassIndex = 0; PassIndex < MaxModePasses && CanModeImprove(Best) && !IsOverBudget(); ++PassIndex)
				{
					bool bImproved = false;
					for (int32 ModeIndex = 0; ModeIndex < ModeControls.Num() && CanModeImprove(Best) && !IsOverBudget(); ++ModeIndex)
					{
						const int32 ControlIndex = ModeControls[ModeIndex];
						const FRigControlElement* Control = Controls[ControlIndex];
						if (Control == nullptr)
						{
							continue;
						}
						GetAlternativeValues(*Control, BestValues[ControlIndex], Alternatives[ModeIndex]);
						Influential[ModeIndex] = false;
						bool bKept = false;
						for (const FRigControlValue& Alternative : Alternatives[ModeIndex])
						{
							if (IsOverBudget())
							{
								break;
							}
							const TPair<int32, const FRigControlValue*> Change(ControlIndex, &Alternative);
							double SquaredErrorChange = 0.0;
							const bool bTrialKept = TryModes(MakeArrayView(&Change, 1), Best, BestValues, &SquaredErrorChange);
							Influential[ModeIndex] = Influential[ModeIndex] || FMath::Abs(SquaredErrorChange) > FMath::Square(ModeGain);
							if (bTrialKept)
							{
								bKept = true;
								bImproved = true;
								Fit.bFollowersProbed = false;
								break;
							}
						}
						if (bKept)
						{
							// The kept value changes the alternatives of this control, so they are listed again.
							GetAlternativeValues(*Control, BestValues[ControlIndex], Alternatives[ModeIndex]);
						}
					}
					if (!bImproved && Best.MaxError > ModeGain && CanModeImprove(Best) && !IsOverBudget())
					{
						Best = HoldBest(Best, BestValues);
						if (!Fit.bFollowersProbed)
						{
							ProbeFollowers(Fit.Followers);
							Fit.bFollowersProbed = true;
							Best = HoldBest(Best, BestValues);
						}
						ResolveFollowers(Fit.Followers, false);
						Best = CorrectControls(Best, BestValues);
						for (int32 ModeIndex = 0; ModeIndex < ModeControls.Num() && Best.MaxError > ModeGain && CanModeImprove(Best) && !IsOverBudget(); ++ModeIndex)
						{
							const FRigControlElement* Control = Controls[ModeControls[ModeIndex]];
							if (!Influential[ModeIndex] || Control == nullptr)
							{
								continue;
							}
							bool bKept = false;
							for (const FRigControlValue& Alternative : Alternatives[ModeIndex])
							{
								if (IsOverBudget())
								{
									break;
								}
								if (TryCorrectedMode(ModeControls[ModeIndex], Alternative, Best, BestValues, Fit))
								{
									bKept = true;
									bImproved = true;
									break;
								}
							}
							if (bKept)
							{
								// Each limb can need this step, so the pass goes on with the other controls.
								GetAlternativeValues(*Control, BestValues[ModeControls[ModeIndex]], Alternatives[ModeIndex]);
							}
						}
					}
					for (int32 FirstIndex = 0; !bImproved && FirstIndex < ModeControls.Num() && CanModeImprove(Best) && !IsOverBudget(); ++FirstIndex)
					{
						if (!Influential[FirstIndex])
						{
							continue;
						}
						for (int32 SecondIndex = 0; !bImproved && SecondIndex < ModeControls.Num() && !IsOverBudget(); ++SecondIndex)
						{
							if (SecondIndex == FirstIndex || (Influential[SecondIndex] && SecondIndex < FirstIndex))
							{
								continue;
							}
							for (const FRigControlValue& FirstValue : Alternatives[FirstIndex])
							{
								for (const FRigControlValue& SecondValue : Alternatives[SecondIndex])
								{
									if (IsOverBudget())
									{
										break;
									}
									const TPair<int32, const FRigControlValue*> Changes[] =
									{
										{ModeControls[FirstIndex], &FirstValue},
										{ModeControls[SecondIndex], &SecondValue}
									};
									if (TryModes(Changes, Best, BestValues))
									{
										bImproved = true;
										Fit.bFollowersProbed = false;
										break;
									}
								}
								if (bImproved || IsOverBudget())
								{
									break;
								}
							}
						}
					}
					if (!bImproved)
					{
						break;
					}
				}
			}

			// Finds for each transform control the topmost bone that moves rigidly with it. The rig must hold a solved pose.
			void ProbeFollowers(TArray<FControlRigPoseFitFollower>& OutFollowers)
			{
				OutFollowers.Reset();
				TArray<FTransform> BaseBones;
				BaseBones.SetNumUninitialized(Bones.Num());
				for (int32 FitBoneIndex = 0; FitBoneIndex < Bones.Num(); ++FitBoneIndex)
				{
					BaseBones[FitBoneIndex] = Hierarchy.GetGlobalTransform(Bones[FitBoneIndex].RigBoneIndex);
				}
				// The probes move bones that later controls hang from, so each control compares against its own solved state.
				TArray<FTransform> BaseControls;
				BaseControls.SetNumUninitialized(Controls.Num());
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num(); ++ControlIndex)
				{
					const FRigControlElement* Control = Controls[ControlIndex];
					BaseControls[ControlIndex] = Control != nullptr ? ControlRig.GetControlGlobalTransform(Control->GetFName()) : FTransform::Identity;
				}
				const TArray<FRigControlValue> BaseInputs = SolvedInputs;
				const double ProbeTolerance = 0.5 * Tolerance;
				const FTransform ProbeDelta(FQuat(ProbeAxis, ProbeAngle), ProbeOffset);
				for (int32 ControlIndex = 0; ControlIndex < Controls.Num(); ++ControlIndex)
				{
					FRigControlElement* Control = Controls[ControlIndex];
					if (Control == nullptr || !IsTransformControl(Hierarchy.GetControlSettingsTopology(Control)))
					{
						continue;
					}
					const FName ControlName = Control->GetFName();
					RestoreControls(BaseInputs);

					// Turning the current global transform keeps the probe a delta on the control value, whatever its parent shows now.
					ControlRig.SetControlGlobalTransform(ControlName, ProbeDelta * ControlRig.GetControlGlobalTransform(ControlName), false, Context, false, false, true);
					SolveForward();
					bHoldsBest = false;
					const FTransform ProbedControl = ControlRig.GetControlGlobalTransform(ControlName);
					if (!ProbedControl.Equals(BaseControls[ControlIndex], ProbeTolerance))
					{
						for (int32 FitBoneIndex = 0; FitBoneIndex < Bones.Num(); ++FitBoneIndex)
						{
							const FTransform Moved = Hierarchy.GetGlobalTransform(Bones[FitBoneIndex].RigBoneIndex);
							if (!Bones[FitBoneIndex].bMeasured || Moved.Equals(BaseBones[FitBoneIndex], ProbeTolerance))
							{
								continue;
							}
							const FTransform Rigid = BaseBones[FitBoneIndex].GetRelativeTransform(BaseControls[ControlIndex]) * ProbedControl;
							if (Moved.Equals(Rigid, ProbeTolerance))
							{
								OutFollowers.Add({ControlName, Hierarchy.GetKey(Bones[FitBoneIndex].RigBoneIndex).Name});
								break;
							}

							// A bone can take only the rotation of its control and keep its place, such as a head on a neck.
							const FQuat ControlTurn = ProbedControl.GetRotation() * BaseControls[ControlIndex].GetRotation().Inverse();
							const FQuat TurnedBone = ControlTurn * BaseBones[FitBoneIndex].GetRotation();
							if (Moved.GetTranslation().Equals(BaseBones[FitBoneIndex].GetTranslation(), ProbeTolerance) &&
								Moved.GetRotation().AngularDistance(TurnedBone) * RotationLeverLength <= ProbeTolerance)
							{
								OutFollowers.Add({ControlName, Hierarchy.GetKey(Bones[FitBoneIndex].RigBoneIndex).Name, 0.0, true});
								break;
							}
						}
					}
				}
				RestoreControls(BaseInputs);
			}

			// Turns follower names into control and fit bone indices, parents first, skipping names this rig lacks. Without
			// bUseFloors every follower bone is corrected toward zero error, as in a full fit.
			void ResolveFollowers(TConstArrayView<FControlRigPoseFitFollower> Followers, bool bUseFloors)
			{
				ResolvedFollowers.Reset(Followers.Num());
				TMap<FName, int32> FitBoneIndices;
				FitBoneIndices.Reserve(Bones.Num());
				for (int32 FitBoneIndex = 0; FitBoneIndex < Bones.Num(); ++FitBoneIndex)
				{
					FitBoneIndices.Add(Hierarchy.GetKey(Bones[FitBoneIndex].RigBoneIndex).Name, FitBoneIndex);
				}
				for (int32 FollowerIndex = 0; FollowerIndex < Followers.Num(); ++FollowerIndex)
				{
					const FControlRigPoseFitFollower& Follower = Followers[FollowerIndex];
					const int32* FitBoneIndex = FitBoneIndices.Find(Follower.BoneName);
					const int32 ControlIndex = FindControlIndex(Follower.ControlName);
					if (FitBoneIndex != nullptr && ControlIndex != INDEX_NONE)
					{
						ResolvedFollowers.Add({ControlIndex, *FitBoneIndex, FollowerIndex, bUseFloors ? Follower.Floor : 0.0, Follower.bRotationOnly});
					}
				}
				ResolvedFollowers.StableSort([](const FResolvedFollower& First, const FResolvedFollower& Second)
				{
					return First.FitBoneIndex < Second.FitBoneIndex;
				});
			}

			// Stores the error each follower bone kept after a correction toward zero error, so later imports leave a bone at that floor alone.
			void RecordFollowerFloors(TArray<FControlRigPoseFitFollower>& Followers) const
			{
				for (const FResolvedFollower& Resolved : ResolvedFollowers)
				{
					if (Followers.IsValidIndex(Resolved.FollowerIndex) && Bones.IsValidIndex(Resolved.FitBoneIndex))
					{
						Followers[Resolved.FollowerIndex].Floor = GetBoneError(Resolved.FitBoneIndex);
					}
				}
			}

			// Moves each follower control by the remaining error of its bone, parents first, starting from Inputs. With
			// bCheckEachFollower a move that does not lower the error is undone. Inputs and the rig end on the result.
			FFitScore RunCorrectionPass(bool bCheckEachFollower, const FFitScore& Start, TArray<FRigControlValue>& Inputs)
			{
				FFitScore Current = Start;
				for (const FResolvedFollower& Follower : ResolvedFollowers)
				{
					if (!Controls.IsValidIndex(Follower.ControlIndex) || !Bones.IsValidIndex(Follower.FitBoneIndex) ||
						GetBoneError(Follower.FitBoneIndex) <= Follower.Floor + Tolerance)
					{
						continue;
					}
					FRigControlElement* Control = Controls[Follower.ControlIndex];
					if (Control == nullptr)
					{
						continue;
					}
					const FName ControlName = Control->GetFName();
					RestoreControls(Inputs);
					const FTransform ControlTransform = ControlRig.GetControlGlobalTransform(ControlName);
					const FControlRigPoseFitBone& Bone = Bones[Follower.FitBoneIndex];
					const FTransform BoneTransform = Hierarchy.GetGlobalTransform(Bone.RigBoneIndex);
					FTransform Corrected = BoneTransform.GetRelativeTransform(ControlTransform).Inverse() * Bone.GlobalTransform;
					if (Follower.bRotationOnly)
					{
						// The control turns by the rotation error of the bone and stays where it is.
						const FQuat BoneTurn = Bone.GlobalTransform.GetRotation() * BoneTransform.GetRotation().Inverse();
						Corrected = ControlTransform;
						Corrected.SetRotation((BoneTurn * ControlTransform.GetRotation()).GetNormalized());
					}
					Corrected.SetScale3D(ControlTransform.GetScale3D());
					ControlRig.SetControlGlobalTransform(ControlName, Corrected, false, Context, false, false, true);
					const FFitScore Trial = SolveForward();
					bHoldsBest = false;
					if (!bCheckEachFollower || IsImprovement(Trial, Current))
					{
						Current = Trial;
						Inputs = SolvedInputs;
					}
					else
					{
						RestoreControls(Inputs);
						Current = SolveForward();
					}
				}
				return Current;
			}

			// Corrects the follower controls pass by pass. A pass first moves every follower, since a parent correction can
			// displace children that later followers fix, and checks each move on its own only when the whole pass does not help.
			FFitScore CorrectControls(FFitScore Best, TArray<FRigControlValue>& BestValues)
			{
				Best = HoldBest(Best, BestValues);
				TArray<FRigControlValue> Inputs;
				for (int32 PassIndex = 0; PassIndex < MaxCorrectionPasses && Best.MaxError > Tolerance && !IsOverBudget(); ++PassIndex)
				{
					Inputs = BestValues;
					FFitScore Current = RunCorrectionPass(false, Best, Inputs);
					if (!IsImprovement(Current, Best))
					{
						Best = HoldBest(Best, BestValues);
						Inputs = BestValues;
						Current = RunCorrectionPass(true, Best, Inputs);
					}
					if (!IsImprovement(Current, Best))
					{
						break;
					}
					Best = Current;
					BestValues = Inputs;
					bHoldsBest = true;
				}
				return Best;
			}

			UControlRig& ControlRig;
			URigHierarchy& Hierarchy;
			TConstArrayView<FControlRigPoseFitBone> Bones;
			const TArray<FRigControlElement*>& Controls;
			TArray<FResolvedFollower> ResolvedFollowers;
			TArray<FRigControlValue> SolvedInputs;
			TArray<FTransform> SettleBones;
			TArray<FRigControlValue> TrialValues;
			TArray<FControlRigPoseFitFollower> TrialFollowers;
			FRigControlModifiedContext Context;
			FControlRigPoseFitResult Result;
			double Tolerance = MinimumTolerance;
			bool bHoldsBest = true;
			bool bModesChanged = false;
		};
	}

	FControlRigPoseFitResult FitControlRigPose(UControlRig& ControlRig, URigHierarchy& Hierarchy,
		TConstArrayView<FControlRigPoseFitBone> Bones, FControlRigPoseFit& Fit)
	{
		FPoseFitter Fitter(ControlRig, Hierarchy, Bones);
		return Fitter.Run(Fit);
	}
}
