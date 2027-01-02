// sony_access.c - PlayStation Access controller over USB
#include "sony_access_usb.h"
#include "sony_access.h"
#include "core/router/router.h"

static void process_sony_access(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len)
{
  if (len < 1 || report[0] != 0x01) return;

  input_event_t event;
  init_input_event(&event);
  event.dev_addr = dev_addr;
  event.instance = instance;
  event.type = INPUT_TYPE_GAMEPAD;
  event.transport = INPUT_TRANSPORT_USB;
  event.button_count = 10;

  if (!sony_access_decode(&event, report + 1, len - 1)) return;

  // keep analog within range [1-255]
  ensureAllNonZero(&event.analog[ANALOG_LX], &event.analog[ANALOG_LY],
                   &event.analog[ANALOG_RX], &event.analog[ANALOG_RY]);
  router_submit_input(&event);
}

DeviceInterface sony_access_interface = {
  .name = "PlayStation Access",
  .is_device = sony_access_is_device,
  .process = process_sony_access,
};
