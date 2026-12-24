module.exports = [
  {
    type: 'heading',
    defaultValue: 'ascii'
  },
  {
    type: 'section',
    items: [
      {
        type: 'radiogroup',
        messageKey: 'STYLE',
        label: 'Digit style',
        defaultValue: '2',
        // The values match the Style enum in src/c/ascii.c.
        options: [
          { label: 'Mosaic', value: '0' },
          { label: 'Extruded', value: '1' },
          { label: 'Packed', value: '2' },
          { label: 'Stacked', value: '3' }
        ]
      }
    ]
  },
  {
    type: 'submit',
    defaultValue: 'Save'
  }
];
