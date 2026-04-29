#include <pebble.h>
#include <stdint.h>

//
// Types & consts.
//

// Where our settings exist in persistent storage.
#define SETTINGS_KEY 1

// The maximum length of the capture we'll send.
#define MAX_ERROR_LENGTH (256)
#define MAX_CAPTURE_LENGTH (1024)

// The maximum send and receive sizes from the JS size.
#define MAX_JS_RECEIVE_LENGTH (MAX_ERROR_LENGTH + 64)
#define MAX_JS_SEND_LENGTH (MAX_CAPTURE_LENGTH + 64)

static const int GPadding = 20;
static const int GTextHeight = 20;

typedef enum TanaCaptureType {
  TanaNone,
  TanaText,
  TanaTask,
  TanaIdea
} GTanaCaptureType;

// TODO: trim lengths
typedef char TanaApiKey[128];
typedef char TanaNodeId[32];

static struct {
  bool have_api_key;
} s_app_settings;

// Constants for our text arrays.
typedef enum {
  Top = 0,
  Middle = 1,
  Bottom = 2,
} ButtonType;

const char k_button_labels[][16] = {
  "capture #idea",
  "capture",
  "capture #task",
};

const GTanaCaptureType k_button_capture_types[] = {
  TanaIdea,
  TanaText,
  TanaTask,
};

//
// String messages
//
const char *k_message_no_api_key = "To use this app, first configure a Tana API key from the pebble app.";
const char *k_message_no_microphone = "This app requires dictation, but your Pebble doesn't have a microphone. :(";


//
// UI elements
//

// Main window.
static Window *s_main_window = 0;
static TextLayer *s_text_top = 0;
static TextLayer *s_text_middle = 0;
static TextLayer *s_text_bottom = 0;

// Error window.
static Window *s_error_window = 0;
static TextLayer *s_text_error_info = 0;

//
// App state.
//

// Dictation state.
static bool s_phone_link_ready = false;
static DictationSession *s_dictation_session = 0;
static GTanaCaptureType s_capture_type;

// Pointer to the most recent error message.
const char *s_error_message = "";
char s_error_buffer[MAX_ERROR_LENGTH + 1];
GColor s_error_color = GColorDarkCandyAppleRed; 


/// Shows a text message across the full screen.
/// Text *must* be a constant string with static lifetime.
static void show_fullscreen_text(const char *text) {
  // Splat our text in our error window...
  s_error_message = text;
  
  // .. and squish it atop the window stack.
  window_stack_push(s_error_window, true);
}

/// Shows an error message across the full screen.
/// Text *must* be a constant string with static lifetime.
static void show_error(const char *text) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "[E] %s\n", text);
  
  s_error_color = GColorDarkCandyAppleRed;
  show_fullscreen_text(text);
}

static void copy_and_show_error(const char *text) {
  strncpy(s_error_buffer, text, sizeof(s_error_buffer) - 1);
  show_error(s_error_buffer);
}

/// Shows an info message across the full screen.
/// Text *must* be a constant string with static lifetime.
static void show_info(const char *text) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "[I] %s\n", text);
  
  s_error_color = GColorBlack;
  show_fullscreen_text(text);
}


static void hide_fullscreen_text() {
  if (!s_error_window) {
    return;
  }
  
  if (window_stack_contains_window(s_error_window)) {
    window_stack_remove(s_error_window, true);
  }
}


static int reprime_tana_message(uint32_t message_type, const char *message){
  DictionaryIterator *out_iter;
  
  // Start our message again...
  AppMessageResult result = app_message_outbox_begin(&out_iter);
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "failed to prepare outbox for pebblekit communication (%d)\n", (int)result);
    show_error("Failed to prepare outbox for pebblkit communication! =(");
    return E_ERROR;
  }
  
  // ... and fill it with the data to be sent.
  dict_write_cstring(out_iter, message_type, message);
  return S_SUCCESS;
}


static void retry_timer_handler(void *context) {
  AppMessageResult result = app_message_outbox_send();
  if(result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Error sending the prepared text to tana (%d)", (int)result);
    show_error("Failed to send text to tana!");
    return;
  }
}


static void wait_and_retry_tana_message() {
  const int retry_interval_ms = 500;
  app_timer_register(retry_interval_ms, retry_timer_handler, NULL);
}


static int send_tana_data_to_pebblekit(const char *text, GTanaCaptureType type) {
  uint32_t message_type;
  
  switch(type) {
    
    case TanaText:
      message_type = MESSAGE_KEY_captureText;
      break;
    
    case TanaTask:
      message_type = MESSAGE_KEY_captureTask;
      break;
    
    case TanaIdea:
      message_type = MESSAGE_KEY_captureIdea;
      break;
      
    // We never should get here.
    default:
      APP_LOG(APP_LOG_LEVEL_ERROR, "got a dictation result while our status says we're not sending anything to Tana; logic error\n");
      return E_INVALID_OPERATION;
  }

  // Prepare to send to the host.
  DictionaryIterator *out_iter;
  AppMessageResult result = app_message_outbox_begin(&out_iter);
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "failed to prepare outbox for pebblekit communication (%d)\n", (int)result);
    show_error("Failed to prepare outbox for pebblekit communication! =(");
    return E_ERROR;
  }
  
  // Create a simple RPC with just the text to be sent to Tana, and send it.
  dict_write_cstring(out_iter, message_type, text);
  
  // We'll send this immediately, if ready; if not, we'll pretend we got a busy result
  // and retry.
  if (s_phone_link_ready) {
    result = app_message_outbox_send();
    if (result == APP_MSG_BUSY) { 
      int rc = reprime_tana_message(message_type, text);
      if (rc != S_SUCCESS) {
        return rc;
      }
    }
  } else {
    result = APP_MSG_BUSY;
  }

  // FIXME: replace with displaying an animation
  show_info("Sending...");

  // If we weren't able to get the message out due to a lack of readiness, we'll
  // schedule an app message for _later_. We only retry this once.
  if (result == APP_MSG_BUSY) {
    APP_LOG(APP_LOG_LEVEL_WARNING, "Phone link wasn't ready, waiting 500ms.");
    wait_and_retry_tana_message(); 
    
    return E_BUSY;
  }
  else if(result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Error sending the prepared text to tana (%d)", (int)result);
    show_error("Failed to send text to tana!");
    
    return E_ERROR;
  }

  return S_SUCCESS;
}


static void handle_capture_complete(DictationSession *session, DictationSessionStatus status, char *transcription, void *context) {
  if (status != DictationSessionStatusSuccess) {
    // FIXME: show error
    APP_LOG(APP_LOG_LEVEL_INFO, "dictation aborted with status %d\n", status);
    return;
  }
  
  // Finally, send the data to Tana...
  send_tana_data_to_pebblekit(transcription, s_capture_type);
}


static void start_capture_to_tana(GTanaCaptureType type) {
   if (!s_dictation_session) {
    s_dictation_session = dictation_session_create(MAX_CAPTURE_LENGTH, handle_capture_complete, NULL);
  }
  
  // Stop any existing session...
  if (type != TanaNone) {
    dictation_session_stop(s_dictation_session);
  } 
  
  // ... store our destination ...
  s_capture_type = type;
  
  // ... and start the dictation itself.
  dictation_session_start(s_dictation_session);
}


static void handle_click_for(GTanaCaptureType type) {
  start_capture_to_tana(type);
}

static void top_click_handler(ClickRecognizerRef recognizer, void *context) {
  handle_click_for(k_button_capture_types[Top]);
}

static void middle_click_handler(ClickRecognizerRef recognizer, void *context) {
  handle_click_for(k_button_capture_types[Middle]);
}

static void bottom_click_handler(ClickRecognizerRef recognizer, void *context) {
  handle_click_for(k_button_capture_types[Bottom]);
}

static void click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, top_click_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, middle_click_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, bottom_click_handler);
}

static TextLayer *create_simple_text(Window *window, const char *text, GRect frame, GTextAlignment alignment) {
  Layer *window_layer = window_get_root_layer(window);

  TextLayer *text_layer = text_layer_create(frame);
  text_layer_set_text(text_layer, text);
  text_layer_set_text_alignment(text_layer, alignment);
  layer_add_child(window_layer, text_layer_get_layer(text_layer));
  
  return text_layer;
}

void try_enter_running_state() {

#if !defined(PBL_MICROPHONE)
  // Ideally, this will never be displayed, because we opt out of building for original Pebbles.
  show_error(k_message_no_microphone);
  return;
#endif
  
  // Check to make sure we have an API key.
  if (!s_app_settings.have_api_key) {
    show_error(k_message_no_api_key);
    return;
  }
  
  // If we got here, none of our checks failed; show the main app.
  hide_fullscreen_text();
  window_stack_push(s_main_window, true);
}


static void error_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);
  
  // Create a place for our errors.
  s_text_error_info  = create_simple_text(window, s_error_message, GRect(0, 0, bounds.size.w, bounds.size.h), GTextAlignmentCenter);
  text_layer_enable_screen_text_flow_and_paging(s_text_error_info, GPadding);
  text_layer_set_text_color(s_text_error_info, s_error_color);
  
}

static void error_window_unload(Window *window) {
  text_layer_destroy(s_text_error_info);
}

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);
  
  // Create our button labels.
  s_text_top    = create_simple_text(window, k_button_labels[Top], GRect(0, GPadding, bounds.size.w, GTextHeight), GTextAlignmentRight);
  s_text_middle = create_simple_text(window, k_button_labels[Middle], GRect(0, (bounds.size.h / 2) - (GTextHeight / 2), bounds.size.w, GTextHeight), GTextAlignmentRight);
  s_text_bottom = create_simple_text(window, k_button_labels[Bottom], GRect(0, bounds.size.h - GTextHeight - GPadding, bounds.size.w, GTextHeight), GTextAlignmentRight);
  
  // TODO: place a logo or equivalent on the left-hand side
}

static void main_window_unload(Window *window) {
  text_layer_destroy(s_text_top);
  text_layer_destroy(s_text_middle);
  text_layer_destroy(s_text_bottom);
}


static void message_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *find_result;
  
  // We technically get a 'ready' event when the phone is ready to receive data,
  // but we won't look for it specifically, because receiving any event means we're
  // ready for data.
  s_phone_link_ready = true;

  // If we're being notified of a new success, handle it.
  find_result = dict_find(iter, MESSAGE_KEY_successResult);
  if (find_result) {
    APP_LOG(APP_LOG_LEVEL_INFO, "[I] phone indicates success! closing");

    // FIXME: show success / sent animation, here
    window_stack_pop_all(true);
  }

  // If we're being notified of a new failure, handle that.
  find_result = dict_find(iter, MESSAGE_KEY_errorResult);
  if (find_result) {
    APP_LOG(APP_LOG_LEVEL_INFO, "[E] phone indicates failure: %s", find_result->value->cstring);
    copy_and_show_error(find_result->value->cstring);
  }

  // If we're being notified of a new API key state, store that, to speed startup.
  // There's no point sending it over to the watch; PebbleKit will handle the data.
  find_result = dict_find(iter, MESSAGE_KEY_haveApiKey);
  if (find_result) {
    s_app_settings.have_api_key = (find_result->value->int32 != 0);
    APP_LOG(APP_LOG_LEVEL_INFO, "[I] status update from phone: %s\n", s_app_settings.have_api_key ? "have API key" : "no API key");
  
    // If we just got an API key, try to enter the running state.
    if (s_app_settings.have_api_key) {
      try_enter_running_state();
    }
  }
  
  // Persist our settings data.
  persist_write_data(SETTINGS_KEY, &s_app_settings, sizeof(s_app_settings));
}
  
  
static void restore_persisted_settings(void) {
  // Clear our data before we fill anything in, so we have properly null terminated strings. 
  memset(&s_app_settings, 0, sizeof(s_app_settings));  
  persist_read_data(SETTINGS_KEY, &s_app_settings, sizeof(s_app_settings));
  
  if (s_app_settings.have_api_key) {
    APP_LOG(APP_LOG_LEVEL_INFO, "I remember you having set up an API key, and I haven't seen it removed; skipping that check.");
  }
}


static void init(void) {
  // Create our simple, single window.
  s_main_window = window_create();
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load,
    .unload = main_window_unload,
  });
  
    // Create our simple, single window.
  s_error_window = window_create();
  window_set_window_handlers(s_error_window, (WindowHandlers) {
    .load = error_window_load,
    .unload = error_window_unload,
  });
  
  // Allow our app to be configured.
  restore_persisted_settings();
  app_message_register_inbox_received(message_received_handler);

  // Open AppMessage
  app_message_open(MAX_JS_RECEIVE_LENGTH, MAX_JS_SEND_LENGTH);
  
  // We'll simply trigger captures based on which button is hit.
  window_set_click_config_provider(s_main_window, click_config_provider);
  try_enter_running_state();
}

static void deinit(void) {
  window_destroy(s_main_window);
  window_destroy(s_error_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
