#include "meter_store.h"

#include <esp_heap_caps.h>
#include <stdarg.h>

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static MeterRec *ring = nullptr;
static uint32_t cap = 0, count = 0, epoch = 0;
static volatile bool has_b = false;

static constexpr uint32_t MAX_MARKS = 64;
static MeterMark marks[MAX_MARKS];
static uint32_t n_marks = 0;

static constexpr uint32_t LOG_N = 40;
static String log_text[LOG_N];
static float log_t[LOG_N];
static uint32_t log_count = 0;
static SemaphoreHandle_t log_lock;

static QueueHandle_t cmd_q;

void store_begin() {
  // With PSRAM: about 1.6 h of 100 ms lines (both channels, 3 MB).
  // Without: about 3 min.
  uint32_t want = 60000;
  if (psramFound()) {
    ring = (MeterRec *)heap_caps_malloc(want * sizeof(MeterRec),
                                         MALLOC_CAP_SPIRAM);
  }
  if (!ring) {
    want = 1800;
    ring = (MeterRec *)malloc(want * sizeof(MeterRec));
  }
  cap = ring ? want : 0;
  log_lock = xSemaphoreCreateMutex();
  cmd_q = xQueueCreate(16, 1);
}

uint32_t store_capacity() { return cap; }

void store_add(const MeterRec &r) {
  if (!cap) return;
  portENTER_CRITICAL(&mux);
  ring[count % cap] = r;
  count++;
  portEXIT_CRITICAL(&mux);
}

void store_clear(bool b) {
  portENTER_CRITICAL(&mux);
  has_b = b;
  count = 0;
  n_marks = 0;
  epoch++;
  portEXIT_CRITICAL(&mux);
}

uint32_t store_epoch() { return epoch; }
void store_note_b() { has_b = true; }
bool store_has_b() { return has_b; }

void store_range(uint32_t *first, uint32_t *end) {
  portENTER_CRITICAL(&mux);
  *end = count;
  *first = count > cap ? count - cap : 0;
  portEXIT_CRITICAL(&mux);
}

uint32_t store_copy(uint32_t from, MeterRec *out, uint32_t max) {
  uint32_t n = 0;
  portENTER_CRITICAL(&mux);
  uint32_t first = count > cap ? count - cap : 0;
  if (from < first) from = first;
  while (n < max && from + n < count) {
    out[n] = ring[(from + n) % cap];
    n++;
  }
  portEXIT_CRITICAL(&mux);
  return n;
}

float store_mark(const char *label) {
  float t = 0;
  portENTER_CRITICAL(&mux);
  if (count && cap) t = ring[(count - 1) % cap].t;
  if (n_marks < MAX_MARKS) {
    marks[n_marks].t = t;
    strlcpy(marks[n_marks].label, label && *label ? label : "mark",
            sizeof(marks[0].label));
    n_marks++;
  }
  portEXIT_CRITICAL(&mux);
  return t;
}

uint32_t store_marks(MeterMark *out, uint32_t max) {
  portENTER_CRITICAL(&mux);
  uint32_t n = n_marks < max ? n_marks : max;
  memcpy(out, marks, n * sizeof(MeterMark));
  portEXIT_CRITICAL(&mux);
  return n;
}

void meter_note(const char *fmt, ...) {
  char buf[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.printf("# %s\n", buf);
  if (!log_lock) return;
  xSemaphoreTake(log_lock, portMAX_DELAY);
  log_text[log_count % LOG_N] = buf;
  log_t[log_count % LOG_N] = meter_now_s();
  log_count++;
  xSemaphoreGive(log_lock);
}

uint32_t store_log(String *out, float *t, uint32_t max) {
  if (!log_lock) return 0;
  xSemaphoreTake(log_lock, portMAX_DELAY);
  uint32_t have = log_count < LOG_N ? log_count : LOG_N;
  uint32_t n = have < max ? have : max;
  uint32_t start = log_count - n;
  for (uint32_t i = 0; i < n; i++) {
    out[i] = log_text[(start + i) % LOG_N];
    t[i] = log_t[(start + i) % LOG_N];
  }
  xSemaphoreGive(log_lock);
  return n;
}

void store_queue_cmd(char c) {
  if (cmd_q) xQueueSend(cmd_q, &c, 0);
}

bool store_take_cmd(char *c) {
  return cmd_q && xQueueReceive(cmd_q, c, 0) == pdTRUE;
}
