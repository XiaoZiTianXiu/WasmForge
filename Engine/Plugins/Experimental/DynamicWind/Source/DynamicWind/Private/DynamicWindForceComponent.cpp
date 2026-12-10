// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindForceComponent.h"

#include "DynamicWindSubsystem.h"
#include "Engine/Engine.h"
#include "MeshElementCollector.h"
#include "PrimitiveDrawingUtils.h"
#include "DynamicWindLog.h"
#include "Engine/World.h"

namespace
{
	constexpr float DefaultTurbulence = 1.0f;
	constexpr float MaxTurbulence = 100.0f;
}

UDynamicWindForceComponent::UDynamicWindForceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsOnUpdateTransform = true;

	// Wind forces don't participate in collision; they're a spatial query primitive only.
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCollisionResponseToAllChannels(ECR_Ignore);

	// Default visualization color so the wireframe sphere reads as "wind force" in the editor.
	ShapeColor = FColor(80, 200, 230);
	SphereRadius = 800.0f;
}

FPrimitiveSceneProxy* UDynamicWindForceComponent::CreateSceneProxy()
{
	class FDynamicWindForceSceneProxy final : public FPrimitiveSceneProxy
	{
	public:
		FDynamicWindForceSceneProxy(const UDynamicWindForceComponent* InComponent)
			: FPrimitiveSceneProxy(InComponent)
			, Color(InComponent->ShapeColor)
			, Radius(InComponent->GetScaledSphereRadius())
			, HalfHeight(InComponent->GetEffectiveHalfHeight() * InComponent->GetComponentScale().GetAbsMax())
			, LobeAmount(InComponent->GetLobeAmount())
			, SwirlCoreRadius(InComponent->GetSwirlCoreRadius())
			, ConeAngle(InComponent->GetConeAngle())
			, Basis(InComponent->GetBasis())
			, LineThickness(InComponent->LineThickness)
		{
			bWillEverBeLit = false;
		}

		SIZE_T GetTypeHash() const override
		{
			static size_t UniquePointer;
			return reinterpret_cast<size_t>(&UniquePointer);
		}

		void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
			{
				if ((VisibilityMap & (1u << ViewIndex)) == 0)
				{
					continue;
				}

				FPrimitiveDrawInterface* PDI = Collector.GetPDI(ViewIndex);

				// GetViewSelectionColor would replace ShapeColor outright with the editor selection
				// colour, which hides the authored hue for as long as the component is selected --
				// i.e. the whole time it is being tuned. Brighten instead so several forces stay
				// distinguishable while still reading as selected.
				const FLinearColor BaseColor(Color);
				const bool bHighlighted = IsSelected() || IsHovered();
				const FLinearColor DrawColor = bHighlighted
					? FLinearColor(BaseColor.R * 2.0f, BaseColor.G * 2.0f, BaseColor.B * 2.0f, BaseColor.A)
					: BaseColor;
				const FMatrix& LocalToWorld = GetLocalToWorld();
				const FVector Origin = LocalToWorld.GetOrigin();
				const FVector AxisX = LocalToWorld.GetUnitAxis(EAxis::X);
				const FVector AxisY = LocalToWorld.GetUnitAxis(EAxis::Y);
				const FVector AxisZ = LocalToWorld.GetUnitAxis(EAxis::Z);

				FMatrix AxisToWorld = LocalToWorld;
				AxisToWorld.RemoveScaling();
				AxisToWorld.SetOrigin(Origin);

				switch (Basis)
				{
				case EDynamicWindForceBasis::Cone:
				{
					TArray<FVector> ConeVerts;
					const float ClampedConeAngleDegrees = FMath::Clamp(ConeAngle, 1.0f, 89.0f);
					DrawWireCone(PDI, ConeVerts, AxisToWorld, Radius, ClampedConeAngleDegrees, 24, DrawColor, SDPG_World, LineThickness);
					break;
				}

				case EDynamicWindForceBasis::Swirl:
				{
					DrawForceVolume(PDI, Origin, AxisZ, AxisX, AxisY, DrawColor, Radius, HalfHeight, 0.0f, LineThickness);

					const float CoreRadius = FMath::Clamp(SwirlCoreRadius, 1.0f, Radius);
					DrawCircle(PDI, Origin, AxisX, AxisY, DrawColor, CoreRadius, 32, SDPG_World, LineThickness);

					for (int32 SpinIndex = 0; SpinIndex < 4; ++SpinIndex)
					{
						const float Angle = 2.0f * UE_PI * SpinIndex / 4.0f;
						const FVector RadialDir = AxisX * FMath::Cos(Angle) + AxisY * FMath::Sin(Angle);
						const FVector Tangent = FVector::CrossProduct(AxisZ, RadialDir).GetSafeNormal();
						FMatrix SpinArrow = FRotationMatrix::MakeFromX(Tangent);
						SpinArrow.SetOrigin(Origin + RadialDir * CoreRadius);
						DrawDirectionalArrow(PDI, SpinArrow, DrawColor, CoreRadius * 0.6f, CoreRadius * 0.15f, SDPG_World, LineThickness);
					}
					FMatrix ArrowToWorld = FRotationMatrix::MakeFromX(AxisZ);
					ArrowToWorld.SetOrigin(Origin + AxisZ * HalfHeight);
					DrawDirectionalArrow(PDI, ArrowToWorld, DrawColor, Radius * 0.5f, Radius * 0.08f, SDPG_World, LineThickness);
					break;
				}

				case EDynamicWindForceBasis::Directional:
				{
					DrawForceVolume(PDI, Origin, AxisX, AxisY, AxisZ, DrawColor, Radius, HalfHeight, 0.0f, LineThickness);

					for (int32 FlowIndex = 0; FlowIndex < 4; ++FlowIndex)
					{
						const float Angle = 2.0f * UE_PI * FlowIndex / 4.0f;
						const FVector Offset = (AxisY * FMath::Cos(Angle) + AxisZ * FMath::Sin(Angle)) * (Radius * 0.55f);
						FMatrix FlowArrow = AxisToWorld;
						FlowArrow.SetOrigin(Origin + Offset - AxisX * (Radius * 0.5f));
						DrawDirectionalArrow(PDI, FlowArrow, DrawColor, Radius, Radius * 0.07f, SDPG_World, LineThickness);
					}
					break;
				}

				default:
				{
					DrawForceVolume(PDI, Origin, AxisX, AxisY, AxisZ, DrawColor, Radius, HalfHeight, LobeAmount, LineThickness);
					break;
				}
				}

			}
		}

		FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bDynamicRelevance = true;
			Result.bEditorPrimitiveRelevance = UseEditorCompositing(View);
			return Result;
		}

		uint32 GetMemoryFootprint() const override
		{
			return sizeof(*this) + GetAllocatedSize();
		}

	private:
		// Mirrors the shader: the extent profile r(theta) = Radius * (1 + LobeAmount * cos(theta)) is
		// swept along the forward capsule segment, so the forward half of the profile is anchored at the
		// far cap and the rear half at the origin. LobeAmount 0 degenerates to a plain capsule.
		static void DrawForceVolume(FPrimitiveDrawInterface* PDI, const FVector& Origin, const FVector& AxisX, const FVector& AxisY, const FVector& AxisZ, const FLinearColor& Color, float InRadius, float InHalfHeight, float InLobeAmount, float Thickness)
		{
			const int32 Segments = 32;
			const FVector ForwardCap = Origin + AxisX * InHalfHeight;

			for (int32 PlaneIndex = 0; PlaneIndex < 2; ++PlaneIndex)
			{
				const FVector Perpendicular = (PlaneIndex == 0) ? AxisY : AxisZ;
				for (int32 SideIndex = 0; SideIndex < 2; ++SideIndex)
				{
					const float Sign = (SideIndex == 0) ? 1.0f : -1.0f;
					FVector Previous = ForwardCap + AxisX * (InRadius * (1.0f + InLobeAmount));
					for (int32 Step = 1; Step <= Segments; ++Step)
					{
						const float Theta = UE_PI * Step / Segments;
						const float CosTheta = FMath::Cos(Theta);
						const float Extent = InRadius * (1.0f + InLobeAmount * CosTheta);
						const FVector CapCenter = (CosTheta >= 0.0f) ? ForwardCap : Origin;
						const FVector Point = CapCenter
							+ AxisX * (Extent * CosTheta)
							+ Perpendicular * (Sign * Extent * FMath::Sin(Theta));
						PDI->DrawLine(Previous, Point, Color, SDPG_World, Thickness);
						Previous = Point;
					}
				}
			}

			for (int32 RingIndex = 1; RingIndex <= 3; ++RingIndex)
			{
				const float Theta = UE_PI * RingIndex / 4.0f;
				const float CosTheta = FMath::Cos(Theta);
				const float Extent = InRadius * (1.0f + InLobeAmount * CosTheta);
				const FVector CapCenter = (CosTheta >= 0.0f) ? ForwardCap : Origin;
				DrawCircle(PDI, CapCenter + AxisX * (Extent * CosTheta), AxisY, AxisZ, Color, Extent * FMath::Sin(Theta), 24, SDPG_World, Thickness);
			}

			if (InHalfHeight > UE_KINDA_SMALL_NUMBER)
			{
				DrawCircle(PDI, Origin, AxisY, AxisZ, Color, InRadius, 24, SDPG_World, Thickness);
			}
		}

		FColor Color;
		float Radius;
		float HalfHeight;
		float LobeAmount;
		float SwirlCoreRadius;
		float ConeAngle;
		EDynamicWindForceBasis Basis;
		float LineThickness;
	};

	return new FDynamicWindForceSceneProxy(this);
}

FBoxSphereBounds UDynamicWindForceComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	const float Scale = LocalToWorld.GetScale3D().GetAbsMax();
	const float ScaledRadius = SphereRadius * Scale;
	const float ScaledHalfHeight = GetEffectiveHalfHeight() * Scale;
	const float ClampedLobeAmount = (Basis == EDynamicWindForceBasis::Radial)
		? FMath::Clamp(LobeAmount, 0.0f, 1.0f)
		: 0.0f;
	const FVector Axis = LocalToWorld.GetUnitAxis(Basis == EDynamicWindForceBasis::Swirl ? EAxis::Z : EAxis::X);
	const FVector Center = LocalToWorld.GetLocation()
		+ Axis * (ScaledRadius * ClampedLobeAmount + ScaledHalfHeight * 0.5f);
	const float BoundingRadius = ScaledRadius * FMath::Sqrt(1.0f + FMath::Square(ClampedLobeAmount)) + ScaledHalfHeight * 0.5f;
	return FBoxSphereBounds(Center, FVector(BoundingRadius), BoundingRadius);
}

void UDynamicWindForceComponent::SetStrength(float InStrength)
{
	const float Clamped = FMath::Max(InStrength, 0.0f);
	if (FMath::IsNearlyEqual(Strength, Clamped))
	{
		return;
	}
	Strength = Clamped;
	PushUpdate();
}

void UDynamicWindForceComponent::SetFalloffPower(float InFalloffPower)
{
	const float Clamped = FMath::Clamp(InFalloffPower, 0.0f, 4.0f);
	if (FMath::IsNearlyEqual(FalloffPower, Clamped))
	{
		return;
	}
	FalloffPower = Clamped;
	PushUpdate();
}

void UDynamicWindForceComponent::SetBaseStrengthMode(EDynamicWindBaseStrengthMode InMode)
{
	if (BaseStrengthMode == InMode)
	{
		return;
	}

	BaseStrengthMode = InMode;
	PushUpdate();
}

void UDynamicWindForceComponent::SetBasis(EDynamicWindForceBasis InBasis)
{
	if (Basis == InBasis)
	{
		return;
	}

	Basis = InBasis;
	MarkRenderStateDirty();
	UpdateBounds();
	PushUpdate();
}

void UDynamicWindForceComponent::SetSwirlCoreRadius(float InSwirlCoreRadius)
{
	const float Clamped = FMath::Max(InSwirlCoreRadius, 1.0f);
	if (FMath::IsNearlyEqual(SwirlCoreRadius, Clamped))
	{
		return;
	}

	SwirlCoreRadius = Clamped;
	MarkRenderStateDirty();
	PushUpdate();
}

void UDynamicWindForceComponent::SetConeAngle(float InConeAngle)
{
	const float Clamped = FMath::Clamp(InConeAngle, 1.0f, 89.0f);
	if (FMath::IsNearlyEqual(ConeAngleDegrees, Clamped))
	{
		return;
	}

	ConeAngleDegrees = Clamped;
	MarkRenderStateDirty();
	PushUpdate();
}

void UDynamicWindForceComponent::SetHalfHeight(float InHalfHeight)
{
	const float Clamped = FMath::Max(InHalfHeight, 0.0f);
	if (FMath::IsNearlyEqual(HalfHeight, Clamped))
	{
		return;
	}

	HalfHeight = Clamped;
	UpdateBounds();
	MarkRenderStateDirty();
	PushUpdate();
}

void UDynamicWindForceComponent::SetTurbulenceRate(float InTurbulenceRate)
{
	const float Clamped = FMath::IsFinite(InTurbulenceRate)
		? FMath::Clamp(InTurbulenceRate, 0.0f, MaxTurbulence)
		: DefaultTurbulence;
	if (FMath::IsNearlyEqual(TurbulenceRate, Clamped))
	{
		return;
	}

	TurbulenceRate = Clamped;
	PushUpdate();
}

void UDynamicWindForceComponent::SetTurbulenceScale(float InTurbulenceScale)
{
	const float Clamped = FMath::IsFinite(InTurbulenceScale)
		? FMath::Clamp(InTurbulenceScale, 0.0f, MaxTurbulence)
		: DefaultTurbulence;
	if (FMath::IsNearlyEqual(TurbulenceScale, Clamped))
	{
		return;
	}

	TurbulenceScale = Clamped;
	PushUpdate();
}

void UDynamicWindForceComponent::SetLobeAmount(float InLobeAmount)
{
	const float Clamped = FMath::Clamp(InLobeAmount, 0.0f, 1.0f);
	if (FMath::IsNearlyEqual(LobeAmount, Clamped))
	{
		return;
	}

	LobeAmount = Clamped;
	UpdateBounds();
	MarkRenderStateDirty();
	PushUpdate();
}

void UDynamicWindForceComponent::SetPropagationHistorySamples(int32 InSampleCount)
{
	const int32 Clamped = FMath::Clamp(InSampleCount, 0, 255);
	if (PropagationHistorySamples == Clamped)
	{
		return;
	}

	PropagationHistorySamples = Clamped;
	PushUpdate();
}

void UDynamicWindForceComponent::SetPropagationSpeed(float InPropagationSpeed)
{
	const float Clamped = UE::DynamicWind::ClampPropagationSpeed(InPropagationSpeed);
	if (FMath::IsNearlyEqual(PropagationSpeed, Clamped))
	{
		return;
	}

	PropagationSpeed = Clamped;
	PushUpdate();
}

void UDynamicWindForceComponent::SetPropagationCompression(float InPropagationCompression)
{
	const float Clamped = FMath::Max(InPropagationCompression, 0.0f);
	if (FMath::IsNearlyEqual(PropagationCompression, Clamped))
	{
		return;
	}

	PropagationCompression = Clamped;
	PushUpdate();
}

void UDynamicWindForceComponent::EmitEvent()
{
	EmitTemporalEvent(BuildEventParameters());
}

void UDynamicWindForceComponent::EmitTemporalEvent(const FDynamicWindTemporalEventParameters& Event)
{
	if (PropagationHistorySamples < 2)
	{
		UE_LOGF(LogDynamicWind, Warning,
			"EmitTemporalEvent ignored on '%ls': PropagationHistorySamples must be at least two.",
			*GetPathName());
		return;
	}

	if (UWorld* World = GetWorld())
	{
		PushUpdate();
		if (UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>())
		{
			Subsystem->EmitTemporalEvent(Handle, Event);
		}
	}
}

void UDynamicWindForceComponent::TriggerShockwave()
{
	FDynamicWindTemporalEventParameters Event;
	Event.Type = EDynamicWindTemporalEventType::Friedlander;
	Event.Duration = 0.12f;
	Event.SuctionStrength = 1.0f;
	EmitTemporalEvent(Event);
}

void UDynamicWindForceComponent::OnRegister()
{
	Super::OnRegister();

	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		return;
	}

	RegisterWithSubsystem();
}

void UDynamicWindForceComponent::OnUnregister()
{
	if (Handle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>())
			{
				Subsystem->QueueForceRelease(Handle);
			}
		}
	}

	Super::OnUnregister();
}

void UDynamicWindForceComponent::BeginDestroy()
{
	UnregisterFromSubsystem();
	Super::BeginDestroy();
}

void UDynamicWindForceComponent::OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	Super::OnUpdateTransform(UpdateTransformFlags, Teleport);
	PushUpdate();
}

#if WITH_EDITOR
void UDynamicWindForceComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	UpdateBounds();
	MarkRenderStateDirty();
	PushUpdate();
}
#endif

FDynamicWindTemporalEventParameters UDynamicWindForceComponent::BuildEventParameters() const
{
	FDynamicWindTemporalEventParameters Event;
	Event.Type = EventType;
	Event.Duration = EventDuration;
	Event.SuctionStrength = EventSuctionStrength;
	Event.AttackTime = EventAttackTime;
	Event.HoldTime = EventHoldTime;
	Event.DecayTime = EventDecayTime;
	return Event;
}

FDynamicWindForceParameters UDynamicWindForceComponent::BuildParameters() const
{
	FDynamicWindForceParameters Params;
	Params.BaseStrengthMode = BaseStrengthMode;
	Params.Origin       = GetComponentLocation();
	Params.Radius         = GetScaledSphereRadius();
	Params.Strength       = Strength;
	Params.FalloffPower   = FalloffPower;
	Params.LobeDirection  = GetLobeDirection();
	Params.LobeAmount     = FMath::Clamp(LobeAmount, 0.0f, 1.0f);
	Params.Basis          = Basis;
	Params.SwirlCoreRadius = SwirlCoreRadius;
	Params.ConeAngleDegrees = ConeAngleDegrees;
	Params.HalfHeight = GetEffectiveHalfHeight();
	Params.TurbulenceScale = TurbulenceScale;
	Params.TurbulenceRate = TurbulenceRate;
	Params.PropagationHistorySamples = PropagationHistorySamples;
	Params.PropagationSpeed = PropagationSpeed;
	Params.PropagationCompression = PropagationCompression;
	return Params;
}

void UDynamicWindForceComponent::RegisterWithSubsystem()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>();
	if (!Subsystem)
	{
		return;
	}

	if (Handle.IsValid() && Subsystem->CancelForceRelease(Handle))
	{
		Subsystem->UpdateForce(Handle, BuildParameters());
		return;
	}

	Handle = Subsystem->RegisterForce(BuildParameters());
}

void UDynamicWindForceComponent::UnregisterFromSubsystem()
{
	if (Handle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>())
			{
				Subsystem->ReleaseForce(Handle);
			}
		}
	}

	Handle = {};
}

void UDynamicWindForceComponent::PushUpdate()
{
	if (!IsRegistered() || !Handle.IsValid())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>();
	if (!Subsystem)
	{
		return;
	}

	Subsystem->UpdateForce(Handle, BuildParameters());
}
