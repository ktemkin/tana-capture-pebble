const TANA_INPUT_ENDPOINT = 'https://europe-west1-tagr-prod.cloudfunctions.net/addToNodeV2';

//
// Core app logic.
//

/// Sends an error message back to the watch for display.
function sendErrorResponse(message) {
  Pebble.sendAppMessage({
    'errorResult': message
  });
}

/// Sends a success message back to the watch for display.
function sendSuccessResponse(message) {
  Pebble.sendAppMessage({
    'successResult': message
  });
}


/// Handles an API response from Tana, and sends it back to the app for display.
function handleTanaApiResponse() {
  // If our call is rejected with an authorization issue, splork that to the other side.
  if (this.status === 401) {
    sendErrorResponse("Tana rejected the provided API key with message: " + this.response);
  } else if (this.status !== 200) {
    sendErrorResponse("Tana responded with an error " + this.status + ": " + this.response);
  } else {
    sendSuccessResponse("Saved!");
  }
}


/// Returns the node contents for the provided message type.
function getNodeContents(message, messageType) {
  return message['capture' + messageType];
}


/// Gets a Tana supertag object from the provided setting.
function supertagFromSetting(settings, settingName) {
  
  // If we have a setting, and it's not falsey per JS, make it a supertag ID.
  if (settingName in settings) {
    if (settings[settingName]) {
      return { 'id': settings[settingName] }; 
    }
  }
  
  // In all other cases, return null.
  return null;
}


/// Returns a supertag from the provided settings name, or one with the default (usualy Tana internal)
/// ID if the setting isn't set.
function supertagFromSettingOrDefault(settings, settingName, defaultId) {
  var supertag = supertagFromSetting(settings, settingName);
  if (supertag === null) {
    supertag = {"id": defaultId};
  }
  
  return supertag;
}


/// Returns the supertag object corresponding to a given type.
function supertagFromType(settings, messageType) {  
  if (messageType === "Task") {
    return supertagFromSettingOrDefault(settings, "TaskTagId", "SYS_T100");
  }
  if (messageType === "Idea") {
    return supertagFromSetting(settings, "IdeaTagId");
  }
  
  // Other types don't have associated supertags.
  return null;
}



// Returns any supertag objects that should be applied to the given message type,
// according to the user's settings, in the format expected by Tana.
function getSupertags(settings, messageType) {
  var supertags = [];
  
  // If everything coming from our app should be tagged, add in that supertag.
  var alwaysTagWith = supertagFromSetting(settings, "AlwaysTagWith");
  if (alwaysTagWith) {
    supertags.push(alwaysTagWith);
  }
  
  // If we have a supertag for this message type, apply it.
  var tagForType = supertagFromType(settings, messageType)
  if (tagForType) {
    supertags.push(tagForType);
  }
  
  return supertags;
}


/// Returns the node where the user wants to put these, if possible.
function getTarget(settings) {
  if ('TargetNode' in settings) {
    return settings['TargetNode'];
  } else {
    return null;
  }
}


// Gets settings from the most stable source: where clay stashes them between runs.
function getSavedSettings() {
  return JSON.parse(localStorage.getItem('clay-settings')) || {};
}

function sendToTana(message) {
  let tanaNode = {};
  let messageType = null;
  let settings = getSavedSettings();

  // Ensure we have our API key.
  if (!('TanaApiKey' in settings)) {
    console.log("No API key found; failing out.");
    return;
  }
  let authToken = settings['TanaApiKey'];
  
  // First, we get the message -type-.
  if ('captureText' in message) {
    messageType = "Text";
  }
  else if ('captureTask' in message) {
    messageType = "Task";
  }
  else if ('captureIdea' in message) {
    messageType = "Idea";
  } else {
    console.log("Invalid message!");
    console.log(JSON.stringify(message));
    Pebble.sendAppMessage({'result': 'Internal error; invalid capture type, see app logs. Sorry T_T.'});
  }
  
  // Next, we fill out the node based on what we know.
  tanaNode['name'] = getNodeContents(message, messageType);
  tanaNode['supertags'] = getSupertags(settings, messageType);
  
  // If the user's specified a target for these, get it.
  // If this winds up being null, we leave the parameter out, and Tana will squish this in the Library.
  let targetNode = getTarget(settings);
  
  // Finally, build our request payload...
  let payload = { 'nodes': [tanaNode] };
  if (targetNode) {
    payload['targetNodeId'] = targetNode;
  }
  
  // .. and send it as a JSON post request.
  let xhr = new XMLHttpRequest();
  xhr.onload = handleTanaApiResponse;

  xhr.open('POST', TANA_INPUT_ENDPOINT);
  xhr.setRequestHeader("Content-Type", "application/json;charset=UTF-8");
  xhr.setRequestHeader("Authorization", "Bearer " + authToken);
  xhr.send(JSON.stringify(payload));
}

//
// App and event logic.
//

// Set up Clay, which will manage our settings.
let Clay = require('@rebble/clay');
let clayConfig = require('./config');
let clay = new Clay(clayConfig, null, {autoHandleEvents: false} );

// Notify the app when we're able to pass data through the phone.
Pebble.addEventListener('ready', function(e) {
  Pebble.sendAppMessage({'ready': 1})
})

// We disable automatic event handling, so we'll need to handle showConfiguration ourselves.
Pebble.addEventListener('showConfiguration', function(e) {
  Pebble.openURL(clay.generateUrl());
});

// When the app's data is saved, notify the pebble side of whether we have an API key.
Pebble.addEventListener('webviewclosed', function(e) {
  if (e && !e.response) {
    return;
  }

  // Create a new message for the watch that just notifies it of whether we -have- an API key.
  let settings = clay.getSettings(e.response, false);
  let message = {
    "haveApiKey": settings.TanaApiKey.value.length > 0,
  }

  // ... and send that excerpt to the watch.
  Pebble.sendAppMessage(message);
});


// If we get data _from_ the app, we  should pass it to Tana.
Pebble.addEventListener('appmessage', function(e) {
  sendToTana(e.payload);  
});


