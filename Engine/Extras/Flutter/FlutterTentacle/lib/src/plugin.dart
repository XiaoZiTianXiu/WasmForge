// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'platform/tentacle_api.dart';

/// Holds static functions for the Tentacle plugin.
class TentaclePlugin {
  /// Shut down the plugin, freeing any held resources.
  static void shutdown() {
    TentacleApi.instance.dispose();
  }
}
