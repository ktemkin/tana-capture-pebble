// Worth noting: we don't use the messageKeys here as simple messageKeys; 
// but instead intercept them and send only what the -watch- needs to know down to the watch.
module.exports = [
  {
    "type": "heading",
    "defaultValue": "Tana Configuration"
  },
  {
    "type": "text",
    "defaultValue": "To use this app, you'll need to provide your API token; you may also wish to configure your tags."
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "General"
      },
      {
        "type": "input",
        "messageKey": "TanaApiKey",
        "defaultValue": "",
        "label": "Workspace API Key"
      },
      {
        "type": "text",
        "defaultValue": "If you provide a tag ID (can be extracted from 'Copy (HTML formatted)' or 'Show API schema'), this will be added to all captured data."
      },
      {
        "type": "input",
        "messageKey": "AlwaysTagWith",
        "defaultValue": "",
        "label": "Apply tag"
      },
      {
        "type": "text",
        "defaultValue": "If you provide a node ID (can be extracted from 'Copy (HTML formatted)' or 'Show API schema'), data will be sent to that node. Leaving this blank will target the top-level (library); the special values INBOX and SCHEMA are also allowed. (Sorry, Tana doesn't support TODAY T_T.)"
      },
      {
        "type": "input",
        "messageKey": "TargetNode",
        "defaultValue": "",
        "label": "Target"
      },
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Tags"
      },
      {
        "type": "text",
        "defaultValue": "Leave these blank to use the built-in Tana base Task and Reflection types; or use 'Copy (HTML formatted)' or 'Show API schema' and extract the nodeID paramter."
      },
      {
        "type": "input",
        "messageKey": "TaskTagId",
        "defaultValue": "",
        "label": "Task Supertag ID"
      },
      {
        "type": "input",
        "messageKey": "IdeaTagId",
        "defaultValue": "",
        "label": "Idea Supertag ID"
      },
    ]
  },
  {
    "type": "submit",
    "defaultValue": "Save Settings"
  }
];
