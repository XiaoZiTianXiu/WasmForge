// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'timecode.dart';

/// Base for classes that provide a timecode synchronized to a source.
abstract class TimecodeSynchronizer {
  /// The current timecode.
  Timecode get timecode;

  /// Clean up any resources this used.
  void dispose();
}
