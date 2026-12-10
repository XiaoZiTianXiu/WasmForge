// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VisualLogger/VisualLoggerDefines.h"

#if UE_DEBUG_RENDERING_ENABLED

#include "VisualLogger/VisualLoggerImmediateRenderSink.h"

#define UE_API REWINDDEBUGGERVLOGRUNTIME_API

namespace UE::RewindDebugger::VLog
{

/**
 * Routes FVisualLogger shape macros to UE::DebugDraw.
 * Lives in RewindDebuggerVLogRuntime (Type=Runtime) so shapes render in standalone game builds too.
 * Registration is handled by FRewindDebuggerVLogRuntimeModule.
 */
class FImmediateRenderSink final : public IVisualLoggerImmediateRenderSink
{
public:
	virtual void DrawSegment(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Start, const FVector& End, const FColor& Color, float Thickness) override;
	virtual void DrawLocation(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Location, float Thickness, const FColor& Color) override;
	virtual void DrawSphere(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Center, float Radius, const FColor& Color, bool bWireframe) override;
	virtual void DrawBox(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FBox& Box, const FMatrix& Matrix, const FColor& Color, bool bWireframe) override;
	virtual void DrawCone(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Origin, const FVector& Direction, float Length, float Angle, const FColor& Color, bool bWireframe) override;
	virtual void DrawCylinder(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Start, const FVector& End, float Radius, const FColor& Color, bool bWireframe) override;
	virtual void DrawCapsule(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Base, float HalfHeight, float Radius, const FQuat& Rotation, const FColor& Color, bool bWireframe) override;
	virtual void DrawPulledConvex(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const TArray<FVector>& ConvexPoints, float MinZ, float MaxZ, const FColor& Color) override;
	virtual void DrawMesh(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const TArray<FVector>& Vertices, const TArray<int32>& Indices, const FColor& Color) override;
	virtual void DrawConvex(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const TArray<FVector>& Points, const FColor& Color) override;
	virtual void DrawArrow(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Start, const FVector& End, const FColor& Color, float Mag) override;
	virtual void DrawDisc(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& Center, const FVector& UpAxis, float Radius, const FColor& Color, float Thickness, bool bWireframe) override;
	virtual void DrawCoordinateSystem(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& AxisLoc, const FRotator& AxisRot, float Scale, const FColor& Color, float Thickness) override;
	virtual void DrawLabel(const UObject* Owner, const FName& Category, ELogVerbosity::Type Verbosity, const FVector& WorldLocation, FStringView Description, const FColor& Color) override;
};

/** Returns the sink owned by FRewindDebuggerVLogRuntimeModule, or nullptr if the module is not loaded. */
UE_API FImmediateRenderSink* GetImmediateRenderSink();

} // UE::RewindDebugger::VLog

#undef UE_API

#endif // UE_DEBUG_RENDERING_ENABLED
