// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLogger/VisualLoggerKismetLibrary.h"
#include "VisualLogger/VisualLogger.h"
#include "Logging/MessageLog.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VisualLoggerKismetLibrary)

#define VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, Format, ...) \
	if (IsInGameThread())\
	{\
		FMessageLog(CategoryName).Info(FText::FromString(FString::Printf((Format), __VA_ARGS__)));\
	}\
	else\
	{\
		FMsg::Logf(__FILE__, __LINE__, UE_FNAME_TO_LOG_CATEGORY_NAME(CategoryName), DefaultVerbosity, (Format), __VA_ARGS__);\
	}

void UVisualLoggerKismetLibrary::RedirectVislog(UObject* SourceOwner, UObject* DestinationOwner)
{
	if (SourceOwner && DestinationOwner)
	{
		REDIRECT_OBJECT_TO_VLOG(SourceOwner, DestinationOwner);
	}
}

void UVisualLoggerKismetLibrary::EnableRecording(const bool bEnabled)
{
#if UE_DEBUG_RECORDING_ENABLED
	FVisualLogger::Get().SetIsRecording(bEnabled);
#endif // UE_DEBUG_RECORDING_ENABLED
}

void UVisualLoggerKismetLibrary::LogText(UObject* WorldContextObject, const FString Text, const FName CategoryName, const bool bAddToMessageLog)
{
#if UE_DEBUG_RECORDING_ENABLED
	FVisualLogger::CategorizedLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogText: '%s'"), *Text);
	}
}

void UVisualLoggerKismetLibrary::LogLocation(UObject* WorldContextObject, const FVector Location, const FString Text, const FLinearColor ObjectColor, const float Radius, const FName CategoryName, const bool bAddToMessageLog)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::LocationLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, Location, static_cast<uint16>(Radius), ObjectColor.ToFColor(true), TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogLocation: '%s' - Location: (%s)"), *Text, *Location.ToString());
	}
}

void UVisualLoggerKismetLibrary::LogWorldText(UObject* WorldContextObject, const FVector WorldLocation, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::WorldTextLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, WorldLocation, ObjectColor.ToFColor(true), TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogWorldText: '%s' - WorldLocation: (%s)"), *Text, *WorldLocation.ToString());
	}
}

void UVisualLoggerKismetLibrary::LogSphere(UObject* WorldContextObject, const FVector Center, const float Radius, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog, const bool bWireframe)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::SphereLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, Center, Radius, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogSphere: '%s' - Center: (%s) | Radius: %f"), *Text, *Center.ToString(), Radius);
	}
}

void UVisualLoggerKismetLibrary::LogCone(UObject* WorldContextObject, const FVector Origin, const FVector Direction, const float Length, const float Angle, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog, const bool bWireframe)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::ConeLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, Origin, Direction, Length, Angle, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogCone: '%s' - Origin: (%s) | Direction: (%s) | Length: %f | Angle: %f"), *Text, *Origin.ToString(), *Direction.ToString(), Length, Angle);
	}
}

void UVisualLoggerKismetLibrary::LogCylinder(UObject* WorldContextObject, const FVector Start, const FVector End, const float Radius, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog, const bool bWireframe)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::CylinderLogf(WorldContextObject, CategoryName, DefaultVerbosity, Start, End, Radius, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogCylinder: '%s' - Start: (%s) | End: (%s) | Radius: %f"), *Text, *Start.ToString(), *End.ToString(), Radius);
	}
}

void UVisualLoggerKismetLibrary::LogCapsule(UObject* WorldContextObject, const FVector Base, const float HalfHeight, const float Radius, const FQuat Rotation, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog, const bool bWireframe)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::CapsuleLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, Base, HalfHeight, Radius, Rotation, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogCapsule: '%s' - Base: (%s) | HalfHeight: %f | Radius: %f | Rotation: (%s)"), *Text, *Base.ToString(), HalfHeight, Radius, *Rotation.ToString());
	}
}

void UVisualLoggerKismetLibrary::LogBox(UObject* WorldContextObject, const FBox Box, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog, const bool bWireframe)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::BoxLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, Box, FMatrix::Identity, ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogBox: '%s' - BoxMin: (%s) | BoxMax: (%s)"), *Text, *Box.Min.ToString(), *Box.Max.ToString());
	}
}

void UVisualLoggerKismetLibrary::LogOrientedBox(UObject* WorldContextObject, const FBox Box, const FTransform Transform, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog, const bool bWireframe)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::BoxLogf(WorldContextObject, CategoryName, DefaultVerbosity
		, Box, Transform.ToMatrixWithScale(), ObjectColor.ToFColor(true), bWireframe, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogOrientedBox: '%s' - BoxMin: (%s) | BoxMax: (%s) | Transform: (%s)"), *Text, *Box.Min.ToString(), *Box.Max.ToString(), *Transform.ToString());
	}
}

void UVisualLoggerKismetLibrary::LogArrow(UObject* WorldContextObject, const FVector SegmentStart, const FVector SegmentEnd, const FString Text, const FLinearColor ObjectColor, const FName CategoryName, const bool bAddToMessageLog, const float ArrowHeadSize)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::ArrowLineLogf(WorldContextObject, CategoryName, DefaultVerbosity, SegmentStart, SegmentEnd, ObjectColor.ToFColor(true), ArrowHeadSize, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogArrow: '%s' - SegmentStart: (%s) | SegmentEnd:(%s)"), *Text, *SegmentStart.ToString(), *SegmentStart.ToString());
	}
}

void UVisualLoggerKismetLibrary::LogCircle(UObject* WorldContextObject, const FVector Center, const FVector UpAxis, const float Radius, const FString Text, const FLinearColor ObjectColor, const float Thickness, const FName CategoryName, const bool bAddToMessageLog, const bool bWireframe)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::DiscLogf(WorldContextObject, CategoryName, DefaultVerbosity, Center, UpAxis, Radius, ObjectColor.ToFColor(true), static_cast<uint16>(Thickness), bWireframe, TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogCircle: '%s' - Center: (%s) | UpAxis: (%s) | Radius: %f"), *Text, *Center.ToString(), *UpAxis.ToString(), Radius);
	}
}

void UVisualLoggerKismetLibrary::LogSegment(UObject* WorldContextObject, const FVector SegmentStart, const FVector SegmentEnd, const FString Text, const FLinearColor ObjectColor, const float Thickness, const FName CategoryName, const bool bAddToMessageLog)
{
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	FVisualLogger::SegmentLogf(WorldContextObject, CategoryName, DefaultVerbosity, SegmentStart, SegmentEnd, ObjectColor.ToFColor(true), static_cast<uint16>(Thickness), TEXT("%s"), *Text);
#endif
	if (bAddToMessageLog)
	{
		VLOG_BP_LIBRARY_ADD_TO_LOG(CategoryName, TEXT("LogSegment: '%s' - SegmentStart: (%s) | SegmentEnd: (%s)")
			, *Text, *SegmentStart.ToString(), *SegmentStart.ToString());
	}
}

#undef VLOG_BP_LIBRARY_ADD_TO_LOG
