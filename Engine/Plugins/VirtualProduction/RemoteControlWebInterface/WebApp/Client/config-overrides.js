// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

const {
  override,
  addBabelPlugin,
  addLessLoader,
  addWebpackAlias,
  useEslintRc,
  enableEslintTypescript,
  overrideDevServer,
  addDecoratorsLegacy,
} = require('customize-cra');
const path = require('path');
const _ = require('lodash');


module.exports = {
  webpack: override(
    addDecoratorsLegacy(),
    useEslintRc(),
    enableEslintTypescript(),
    addBabelPlugin('@babel/plugin-proposal-nullish-coalescing-operator'),
    addBabelPlugin('@babel/plugin-proposal-optional-chaining'),
    addBabelPlugin('@babel/plugin-proposal-class-properties'),
    addLessLoader({ lessOptions: { javascriptEnabled: true } }),
    (config) => {
      const toRemove = ['GenerateSW'];
      for (let plugin of toRemove)
        _.remove(config.plugins, p => p.constructor.name == plugin);

      return config;
    },
  ),
  devServer: overrideDevServer(
    (config) => ({ ...config, proxy: { 
      '/api': 'http://localhost:7001',
     } })
  ),
};
