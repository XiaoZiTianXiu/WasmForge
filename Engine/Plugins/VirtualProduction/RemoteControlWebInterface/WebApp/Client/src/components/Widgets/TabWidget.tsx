// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';


type Props = {
  options: { value: any, label?: string } [];
  prefix?: string;
  value?: any;

  onSelect: (value: any) => void;
};

export class TabWidget extends React.Component<Props> {

  render() {
    const { value, prefix, options, onSelect } = this.props;

    return (
      <div className="tab-widget-wrapper">
        {options.map((option, index) =>
          <button key={index}
                  onClick={onSelect.bind(this, option.value)}
                  data-prefix={prefix}
                  data-value={option.value}
                  className={`btn ${value === option.value ? 'selected' : ''}`}>
            {option.label ?? option.value}
          </button>
        )}
      </div>
    );
  }
}