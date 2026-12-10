// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'epic_scroll_view.dart';

class EpicCommonWidgets {
  /// Preload any shaders required for widgets in the epic_common package.
  static Future preloadShaders() async {
    await EpicScrollView.preloadShaders();
  }

  /// Unload any shaders required for widgets in the epic_common package.
  static void unloadShaders() {
    EpicScrollView.unloadShaders();
  }
}
