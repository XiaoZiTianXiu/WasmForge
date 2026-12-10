// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'dart:typed_data';

import '../api/webrtc_api.g.dart';

extension RtcDataBufferExtension on RtcDataBuffer {
  /// Helper function to get a ByteData view of the buffer's data.
  ByteData get byteData => ByteData.view(data.buffer, data.offsetInBytes);
}
