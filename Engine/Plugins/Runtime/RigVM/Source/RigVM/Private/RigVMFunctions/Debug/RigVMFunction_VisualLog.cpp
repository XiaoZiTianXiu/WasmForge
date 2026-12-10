// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Debug/RigVMFunction_VisualLog.h"
#include "VisualLogger/VisualLogger.h"
#include "RigVMFunctions/Math/RigVMMathLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_VisualLog)

namespace UE::RigVM::Private
{
	constexpr ELogVerbosity::Type DefaultVerbosity = ELogVerbosity::Display;
}

FRigVMFunction_VisualLogText_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED
	FVisualLogger::CategorizedLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogLocation_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::LocationLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Location, static_cast<uint16>(Radius), ObjectColor.ToFColor(true), TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogWorldText_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::WorldTextLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, WorldLocation, ObjectColor.ToFColor(true), TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogSphere_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::SphereLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Center, Radius, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogCone_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::ConeLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Origin, Direction, Length, Angle, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogCylinder_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::CylinderLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Start, End, Radius, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogCapsule_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::CapsuleLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Base, HalfHeight, Radius, Rotation, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogBox_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::BoxLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Box, FMatrix::Identity, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogOrientedBox_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
#if WITH_EDITORONLY_DATA
	const FMatrix BoxMatrix = FRigVMMathLibrary::GetTransformWithNormalizedRotation(ExecuteContext, Transform).ToMatrixWithScale();
#else
	const FMatrix BoxMatrix = Transform.ToMatrixWithScale();
#endif
	FVisualLogger::BoxLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Box, BoxMatrix, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogArrow_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::ArrowLineLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, SegmentStart, SegmentEnd, ObjectColor.ToFColor(true), static_cast<uint16>(ArrowHeadSize), TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogCircle_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::DiscLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, Center, UpAxis, Radius, ObjectColor.ToFColor(true), static_cast<uint16>(Thickness), bWireframe, TEXT("%s"), *Text);
#endif
}

FRigVMFunction_VisualLogSegment_Execute()
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::SegmentLogf(ExecuteContext.GetOwningObject(), Category, UE::RigVM::Private::DefaultVerbosity, SegmentStart, SegmentEnd, ObjectColor.ToFColor(true), static_cast<uint16>(Thickness), TEXT("%s"), *Text);
#endif
}

