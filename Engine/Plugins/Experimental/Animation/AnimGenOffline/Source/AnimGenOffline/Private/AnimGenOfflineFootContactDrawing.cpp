// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineFootContactDrawing.h"
#include "AnimGenOfflineFootContactCalibration.h"
#include "AnimGenOfflineFootContactData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "Containers/ArrayView.h"
#include "DrawDebugLibrary.h"
#include "ISequencer.h"

namespace UE::AnimGenOffline
{
	namespace FootContactDrawing
	{
		constexpr float TrailColorScale = 0.35f;
		constexpr float TrailThicknessCm = 0.0f;
		constexpr float HighlightThicknessCm = 2.0f;

		// Per foot colors, cycled by foot index. By convention left foot is first (red) and right
		// second (green). Unpaired points fall back to the same table indexed by point.
		const FLinearColor ContactPointColors[] = {
			FLinearColor(1.0f, 0.0f, 0.0f), // Red.
			FLinearColor(0.0f, 1.0f, 0.0f), // Green.
			FLinearColor(0.2f, 0.4f, 1.0f), // Blue.
			FLinearColor(1.0f, 0.5f, 0.0f), // Orange.
			FLinearColor(0.0f, 1.0f, 1.0f), // Cyan.
			FLinearColor(1.0f, 0.0f, 1.0f), // Magenta.
		};

		// Ground-plane midpoint between the rear and front joints, at the marker draw height.
		FVector ComputeFootCenter(const FVector& RearPosition, const FVector& FrontPosition, float LiftZCm)
		{
			return FVector((RearPosition.X + FrontPosition.X) * 0.5,
				(RearPosition.Y + FrontPosition.Y) * 0.5, LiftZCm);
		}

		// Draw a horizontal circle on the ground plane below the given position. Used for unpaired points.
		void DrawContactCircle(const FDebugDrawer& Drawer,
		                       const FVector& ContactPosition,
		                       const FLinearColor& Color,
		                       float ThicknessCm,
		                       const FFootContactDrawParams& Params)
		{
			const FVector Center(ContactPosition.X, ContactPosition.Y, Params.CircleLiftZCm);
			// Identity rotation draws the circle in the world XY plane.
			UDrawDebugLibrary::DrawDebugCircle(Drawer, Center, FRotator::ZeroRotator,
				FDrawDebugLineStyle(Color, ThicknessCm), true, Params.CircleRadiusCm, Params.NumCircleSegments);
		}

		// Draw a horizontal circle on the ground plane that encloses both the rear and front joints. The
		// center is their midpoint and the radius covers half the span plus the marker radius for the foot width.
		void DrawEnclosingCircle(const FDebugDrawer& Drawer,
		                         const FVector& RearPosition,
		                         const FVector& FrontPosition,
		                         const FLinearColor& Color,
		                         float ThicknessCm,
		                         const FFootContactDrawParams& Params)
		{
			const FVector Center = ComputeFootCenter(RearPosition, FrontPosition, Params.CircleLiftZCm);
			const double HalfSpan = FVector::Dist2D(RearPosition, FrontPosition) * 0.5;
			const float Radius = static_cast<float>(HalfSpan) + Params.CircleRadiusCm;
			UDrawDebugLibrary::DrawDebugCircle(Drawer, Center, FRotator::ZeroRotator,
				FDrawDebugLineStyle(Color, ThicknessCm), true, Radius, Params.NumCircleSegments);
		}

		// Draw a foot shaped outline on the ground plane, centered between the rear and front joints and
		// oriented from the rear contact toward the front contact. Delegates the shape to the shared debug library.
		void DrawOrientedFoot(const FDebugDrawer& Drawer,
		                      const FVector& RearPosition,
		                      const FVector& FrontPosition,
		                      const FRotator& FootRotation,
		                      const FLinearColor& Color,
		                      float ThicknessCm,
		                      bool bMirror,
		                      const FFootContactDrawParams& Params)
		{
			const FVector Center = ComputeFootCenter(RearPosition, FrontPosition, Params.CircleLiftZCm);

			// The unmirrored outline has its big toe on local +Y, so invert bMirror to keep each toe on its inner edge.
			UDrawDebugLibrary::DrawDebugFoot(Drawer, Center, FootRotation,
				FDrawDebugLineStyle(Color, ThicknessCm), true, 1.0f, !bMirror);
		}

		// Draw a paired foot as either an oriented outline or an enclosing circle, per the draw params.
		void DrawFootPairMarker(const FDebugDrawer& Drawer,
		                        const FVector& RearPosition,
		                        const FVector& FrontPosition,
		                        const FLinearColor& Color,
		                        float ThicknessCm,
		                        bool bMirror,
		                        const FFootContactDrawParams& Params)
		{
			FRotator FootRotation;
			if (Params.bDrawFootShape && TryGetFootContactRotation(FrontPosition - RearPosition, FootRotation))
			{
				DrawOrientedFoot(Drawer, RearPosition, FrontPosition, FootRotation, Color, ThicknessCm, bMirror, Params);
			}
			else
			{
				DrawEnclosingCircle(Drawer, RearPosition, FrontPosition, Color, ThicknessCm, Params);
			}
		}

		/**
		 * Splits the planted samples of one contact point into footsteps and reports one sample to draw for each. A footstep is a run
		 * of samples on consecutive frames that all pass CanJoinFootstep and IsNearFootstepStart.
		 * @param Contacts The planted samples of the contact point, sorted by frame.
		 * @param HighlightFrame The playhead contact frame, or INDEX_NONE.
		 * @param CanJoinFootstep Called with a sample, returns whether it can be part of a footstep, for example because its paired
		 *        joint is planted too.
		 * @param IsNearFootstepStart Called with the index of the footstep's first sample and of a later sample, returns whether the
		 *        later sample is still close enough to the first one to stay in the same footstep.
		 * @param DrawFootstep Called once per footstep with the index of the sample to draw and whether it is the playhead sample. That
		 *        is the playhead sample when the footstep contains the playhead frame and the middle sample otherwise.
		 */
		template <typename CanJoinFootstepType, typename IsNearFootstepStartType, typename DrawFootstepType>
		void ForEachFootstep(TConstArrayView<FAnimGenOfflineFootContact> Contacts,
		                     int32 HighlightFrame,
		                     const CanJoinFootstepType& CanJoinFootstep,
		                     const IsNearFootstepStartType& IsNearFootstepStart,
		                     const DrawFootstepType& DrawFootstep)
		{
			int32 FirstIndex = INDEX_NONE;
			int32 LastIndex = INDEX_NONE;

			// Samples of one footstep sit on consecutive frames, so the playhead sample is found by its frame offset.
			const auto FinishFootstep = [Contacts, HighlightFrame, &DrawFootstep, &FirstIndex, &LastIndex]()
				{
					if (FirstIndex == INDEX_NONE)
					{
						return;
					}
					const int32 FirstFrame = Contacts[FirstIndex].Frame;
					const int32 LastFrame = Contacts[LastIndex].Frame;
					if (HighlightFrame >= FirstFrame && HighlightFrame <= LastFrame)
					{
						DrawFootstep(FirstIndex + (HighlightFrame - FirstFrame), true);
					}
					else
					{
						DrawFootstep(FirstIndex + (LastIndex - FirstIndex) / 2, false);
					}
					FirstIndex = INDEX_NONE;
					LastIndex = INDEX_NONE;
				};

			for (int32 ContactIndex = 0; ContactIndex < Contacts.Num(); ++ContactIndex)
			{
				const FAnimGenOfflineFootContact& Contact = Contacts[ContactIndex];
				if (!CanJoinFootstep(Contact))
				{
					FinishFootstep();
					continue;
				}
				const bool bContinuesFootstep = FirstIndex != INDEX_NONE && Contact.Frame == Contacts[LastIndex].Frame + 1 &&
					IsNearFootstepStart(FirstIndex, ContactIndex);
				if (bContinuesFootstep)
				{
					LastIndex = ContactIndex;
				}
				else
				{
					FinishFootstep();
					FirstIndex = ContactIndex;
					LastIndex = ContactIndex;
				}
			}
			FinishFootstep();
		}
	}

	void DrawFootContactDebugData(const FDebugDrawer& Drawer,
	                              const FAnimGenOfflineFootContactDebugData& FootContactData,
	                              const UAnimGenOfflineGeneratorSection& Section,
	                              const TSharedPtr<ISequencer>& Sequencer,
	                              FFootContactDrawScratch& Scratch,
	                              const FFootContactDrawParams& Params)
	{
		if (!FootContactData.IsValid())
		{
			return;
		}

		// Map the current playhead to a contact frame (frame 0 = section start) so we can brighten
		// the contact points planted right now. Stays INDEX_NONE when no sequencer is available.
		int32 HighlightFrame = INDEX_NONE;
		if (Sequencer.IsValid())
		{
			const FQualifiedFrameTime LocalTime = Sequencer->GetLocalTime();
			const FFrameNumber SectionStart = Section.GetInclusiveStartFrame();
			const FFrameTime RelativeTicks = LocalTime.Time - FFrameTime(SectionStart);
			HighlightFrame = FFrameRate::TransformTime(RelativeTicks, LocalTime.Rate,
				FootContactData.GetFrameRate()).FloorToFrame().Value;
			if (HighlightFrame < 0 || HighlightFrame >= FootContactData.GetNumFrames())
			{
				HighlightFrame = INDEX_NONE;
			}
		}
		DrawFootContactDebugData(Drawer, FootContactData, HighlightFrame, Scratch, Params);
	}

	void DrawFootContactDebugData(const FDebugDrawer& Drawer,
	                              const FAnimGenOfflineFootContactDebugData& FootContactData,
	                              int32 HighlightFrame,
	                              FFootContactDrawScratch& Scratch,
	                              const FFootContactDrawParams& Params)
	{
		using namespace FootContactDrawing;

		if (!FootContactData.IsValid())
		{
			return;
		}

		const int32 NumContactPoints = FootContactData.GetNumContactPoints();

		// Measured on the ground plane, where the markers draw, so a heel lifting in place keeps one footstep.
		const double SplitDistanceSquared = FMath::Square(static_cast<double>(Params.FootstepSplitDistanceCm));

		// Track which points a foot pair already drew so unpaired points still get a single marker.
		// Reuse the caller's buffer, Reset keeps its capacity across frames.
		TArray<bool>& PointDrawnByPair = Scratch.PointDrawnByPair;
		PointDrawnByPair.Reset();
		PointDrawnByPair.SetNumZeroed(NumContactPoints);

		// Oriented feet from paired contact points. The rear point drives the frames and the front
		// position is looked up at the same frame, so a foot draws only when both joints are planted.
		const int32 NumFootPairs = FootContactData.GetNumFootPairs();
		for (int32 PairIndex = 0; PairIndex < NumFootPairs; ++PairIndex)
		{
			const FAnimGenOfflineFootContactPair& FootPair = FootContactData.GetFootPair(PairIndex);

			// The pairs are serialized, so an older or truncated payload can name points that are gone.
			if (!PointDrawnByPair.IsValidIndex(FootPair.RearPointIndex) ||
				!PointDrawnByPair.IsValidIndex(FootPair.FrontPointIndex))
			{
				continue;
			}
			PointDrawnByPair[FootPair.RearPointIndex] = true;
			PointDrawnByPair[FootPair.FrontPointIndex] = true;

			const FLinearColor FootColor = ContactPointColors[PairIndex % UE_ARRAY_COUNT(ContactPointColors)];
			const FLinearColor TrailColor = FootColor * TrailColorScale;

			// Mirror every other foot (left by convention) so the big toe sits on its inner side.
			const bool bMirror = (PairIndex % 2) == 0;

			const TConstArrayView<FAnimGenOfflineFootContact> RearContacts =
				FootContactData.GetContactPoint(FootPair.RearPointIndex).Contacts;
			const int32 FrontPointIndex = FootPair.FrontPointIndex;
			ForEachFootstep(RearContacts, HighlightFrame,
				[&FootContactData, FrontPointIndex](const FAnimGenOfflineFootContact& Contact)
				{
					return FootContactData.IsInContact(FrontPointIndex, Contact.Frame);
				},
				// Both joints must stay put, so a toe turning around a planted heel still shows its new heading.
				[&FootContactData, RearContacts, FrontPointIndex, SplitDistanceSquared](int32 FirstIndex, int32 ContactIndex)
				{
					const FAnimGenOfflineFootContact& FirstContact = RearContacts[FirstIndex];
					const FAnimGenOfflineFootContact& Contact = RearContacts[ContactIndex];
					if (FVector::DistSquared2D(FirstContact.WorldPosition, Contact.WorldPosition) > SplitDistanceSquared)
					{
						return false;
					}
					FVector FirstFrontPosition;
					FVector FrontPosition;
					return FootContactData.TryGetContactPosition(FrontPointIndex, FirstContact.Frame, FirstFrontPosition) &&
						FootContactData.TryGetContactPosition(FrontPointIndex, Contact.Frame, FrontPosition) &&
						FVector::DistSquared2D(FirstFrontPosition, FrontPosition) <= SplitDistanceSquared;
				},
				[&Drawer, &FootContactData, &Params, RearContacts, FrontPointIndex, &FootColor, &TrailColor, bMirror](
					int32 ContactIndex, bool bHighlight)
				{
					const FAnimGenOfflineFootContact& Contact = RearContacts[ContactIndex];
					FVector FrontPosition;
					if (!FootContactData.TryGetContactPosition(FrontPointIndex, Contact.Frame, FrontPosition))
					{
						return;
					}
					DrawFootPairMarker(Drawer, Contact.WorldPosition, FrontPosition, bHighlight ? FootColor : TrailColor,
						bHighlight ? HighlightThicknessCm : TrailThicknessCm, bMirror, Params);
				});
		}

		// Fallback for unpaired points (no ball/toe pairing supplied): a single circle per footstep.
		for (int32 PointIndex = 0; PointIndex < NumContactPoints; ++PointIndex)
		{
			if (PointDrawnByPair[PointIndex])
			{
				continue;
			}

			const TConstArrayView<FAnimGenOfflineFootContact> Contacts = FootContactData.GetContactPoint(PointIndex).Contacts;
			const FLinearColor PointColor = ContactPointColors[PointIndex % UE_ARRAY_COUNT(ContactPointColors)];
			const FLinearColor TrailColor = PointColor * TrailColorScale;
			ForEachFootstep(Contacts, HighlightFrame,
				[](const FAnimGenOfflineFootContact&)
				{
					return true;
				},
				[Contacts, SplitDistanceSquared](int32 FirstIndex, int32 ContactIndex)
				{
					return FVector::DistSquared2D(Contacts[FirstIndex].WorldPosition, Contacts[ContactIndex].WorldPosition) <=
						SplitDistanceSquared;
				},
				[&Drawer, &Params, Contacts, &PointColor, &TrailColor](int32 ContactIndex, bool bHighlight)
				{
					DrawContactCircle(Drawer, Contacts[ContactIndex].WorldPosition, bHighlight ? PointColor : TrailColor,
						bHighlight ? HighlightThicknessCm : TrailThicknessCm, Params);
				});
		}
	}
}
