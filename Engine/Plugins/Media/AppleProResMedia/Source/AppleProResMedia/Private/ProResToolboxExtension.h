// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#ifndef ProResToolboxExtension_h
#define ProResToolboxExtension_h

#include "ProResEncoder.h"
#include "ProResFileWriter.h"

// Implementated on Mac, to reuse internal CMSampleBuffer between PREncoder and ProResFileWriter
PR_EXPORT PRStatus ProResFileWriterAddEncoderSampleBufferToTrack(
	ProResFileWriterRef writer,
	PRPersistentTrackID writerTrackID,
	PREncoderRef		encoder,					/*! @param encoder
														Encoder must have completed a PREncoderFrame, will reuse the last encoded frame.
														Only usable with video track. */
	PRTime				timestamp);					/*! @param timestamp
														OutputPresentationTimeStamp. Use the timestamp in PRSampleTimingInfo.timeStamp. */

#endif /* ProResToolboxExtension_h */
