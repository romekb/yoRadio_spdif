# IRreceiver

Standalone RMT-based IR receiver for the classic ESP32 / ESP32-S3 and ESP-IDF 5.x.

## API

```cpp
#include "IRreceiver/IRreceiver.h"

IRrecv irrecv(IR_PIN);
decode_results irResults;

void setup() {
  irrecv.enableIRIn(true);
}

void loop() {
  if (irrecv.decode(&irResults)) {
    // irResults.value, bits, repeat and decode_type
  }
}
```

The IR demodulator's active-low output is inverted at the RMT input. The RMT
callback only notifies a FreeRTOS task; that task copies captured durations to a
queue and rearms RX. Protocol decoding runs in the caller's task context.

The default 30 ms idle delimiter also accommodates the inter-section pause in
the 64-bit Pioneer protocol. NEC repeat frames remain separated by their longer
inter-frame interval.
