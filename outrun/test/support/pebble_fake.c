/**
 * pebble_fake.c - The host-test fake of the Pebble SDK's AppMessage (declared
 * in pebble.h): one outbox message at a time, like the watch.
 */

#include <pebble.h>

#define FAKE_SENT_MAX 32

static AppMessageInboxReceived s_inbox;
static AppMessageOutboxSent s_sent_cb;
static AppMessageOutboxFailed s_failed_cb;
static DictionaryIterator s_outbox;
static bool s_outbox_open; // begun, not yet sent
static bool s_in_flight;   // sent, awaiting delivered/failed
static DictionaryIterator s_sent[FAKE_SENT_MAX];
static int s_sent_count;

void fake_pebble_reset(void) {
  s_inbox = NULL;
  s_sent_cb = NULL;
  s_failed_cb = NULL;
  s_outbox_open = false;
  s_in_flight = false;
  s_sent_count = 0;
}

void fake_dict_clear(DictionaryIterator *iter) { iter->count = 0; }

Tuple *dict_find(const DictionaryIterator *iter, const uint32_t key) {
  for (int i = 0; i < iter->count; i++) {
    if (iter->tuples[i].key == key) {
      return (Tuple *)&iter->tuples[i];
    }
  }
  return NULL;
}

static Tuple *add_tuple(DictionaryIterator *iter, uint32_t key) {
  Tuple *t = &iter->tuples[iter->count++];
  memset(t, 0, sizeof(*t));
  t->key = key;
  return t;
}

DictionaryResult dict_write_int32(DictionaryIterator *iter, const uint32_t key,
                                  const int32_t value) {
  Tuple *t = add_tuple(iter, key);
  t->length = sizeof(int32_t);
  t->value->int32 = value;
  return DICT_OK;
}

DictionaryResult dict_write_data(DictionaryIterator *iter, const uint32_t key,
                                 const uint8_t *data, const uint16_t size) {
  Tuple *t = add_tuple(iter, key);
  t->length = size;
  memcpy(t->value->data, data, size);
  return DICT_OK;
}

void fake_dict_write_cstring(DictionaryIterator *iter, uint32_t key, const char *s) {
  Tuple *t = add_tuple(iter, key);
  t->length = (uint16_t)(strlen(s) + 1);
  strcpy(t->value->cstring, s);
}

AppMessageInboxReceived app_message_register_inbox_received(AppMessageInboxReceived cb) {
  s_inbox = cb;
  return NULL;
}

AppMessageInboxDropped app_message_register_inbox_dropped(AppMessageInboxDropped cb) {
  (void)cb;
  return NULL;
}

AppMessageOutboxSent app_message_register_outbox_sent(AppMessageOutboxSent cb) {
  s_sent_cb = cb;
  return NULL;
}

AppMessageOutboxFailed app_message_register_outbox_failed(AppMessageOutboxFailed cb) {
  s_failed_cb = cb;
  return NULL;
}

void app_message_deregister_callbacks(void) {
  s_inbox = NULL;
  s_sent_cb = NULL;
  s_failed_cb = NULL;
}

AppMessageResult app_message_open(const uint32_t size_inbound,
                                  const uint32_t size_outbound) {
  (void)size_inbound;
  (void)size_outbound;
  return APP_MSG_OK;
}

AppMessageResult app_message_outbox_begin(DictionaryIterator **iterator) {
  if (s_in_flight || s_outbox_open) {
    return APP_MSG_BUSY;
  }
  fake_dict_clear(&s_outbox);
  s_outbox_open = true;
  *iterator = &s_outbox;
  return APP_MSG_OK;
}

AppMessageResult app_message_outbox_send(void) {
  if (!s_outbox_open) {
    return APP_MSG_BUSY;
  }
  s_outbox_open = false;
  s_in_flight = true;
  if (s_sent_count < FAKE_SENT_MAX) {
    s_sent[s_sent_count++] = s_outbox;
  }
  return APP_MSG_OK;
}

void fake_app_message_deliver(DictionaryIterator *iter) {
  if (s_inbox) {
    s_inbox(iter, NULL);
  }
}

const DictionaryIterator *fake_outbox_sent(int index) {
  return index >= 0 && index < s_sent_count ? &s_sent[index] : NULL;
}

int fake_outbox_sent_count(void) { return s_sent_count; }

bool fake_outbox_in_flight(void) { return s_in_flight; }

void fake_outbox_finish(bool delivered) {
  s_in_flight = false;
  if (delivered) {
    if (s_sent_cb) {
      s_sent_cb(&s_outbox, NULL);
    }
  } else if (s_failed_cb) {
    s_failed_cb(&s_outbox, APP_MSG_SEND_TIMEOUT, NULL);
  }
}
